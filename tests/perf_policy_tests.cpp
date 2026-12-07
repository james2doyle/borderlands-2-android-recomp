#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <rex/core/performance_baseline.h>
#include <rex/graphics/command_processor_work.h>
#include <rex/graphics/pipeline/shader/published_value.h>
#include <rex/graphics/vulkan/cache_file.h>
#include <rex/graphics/vulkan/pipeline_admission.h>
#include <rex/graphics/vulkan/transfer_render_pass.h>

namespace {

int g_passed = 0;
int g_failed = 0;

void Check(bool condition, const char* expression, const char* file, int line) {
  if (condition) {
    ++g_passed;
    return;
  }
  ++g_failed;
  std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expression);
}

#define CHECK(expression) Check((expression), #expression, __FILE__, __LINE__)

void TestBoundedRecordReader() {
  using rex::graphics::vulkan::BoundedRecordReader;
  using rex::graphics::vulkan::CacheFileError;
  using rex::graphics::vulkan::CacheFileLimits;

  const uint32_t words[] = {0x11111111, 0x22222222, 0x33333333};
  CacheFileLimits limits;
  limits.max_record_count = 3;
  limits.max_record_bytes = sizeof(uint32_t);
  BoundedRecordReader reader(reinterpret_cast<const uint8_t*>(words), sizeof(words), limits);
  uint32_t value = 0;
  CHECK(reader.Read(value));
  CHECK(value == 0x11111111);
  CHECK(reader.Read(value));
  CHECK(value == 0x22222222);
  CHECK(reader.Read(value));
  CHECK(value == 0x33333333);
  CHECK(!reader.Read(value));
  CHECK(reader.error() == CacheFileError::kRecordCountExceeded);
  CHECK(reader.valid_bytes() == sizeof(words));
}

void TestReaderRejectsOversizedAndTruncatedRecords() {
  using rex::graphics::vulkan::BoundedRecordReader;
  using rex::graphics::vulkan::CacheFileError;
  using rex::graphics::vulkan::CacheFileLimits;

  const uint8_t bytes[] = {1, 2, 3, 4};
  CacheFileLimits limits;
  limits.max_record_bytes = 2;
  BoundedRecordReader oversized(reinterpret_cast<const uint8_t*>(bytes), sizeof(bytes), limits);
  uint8_t destination[3] = {};
  CHECK(!oversized.ReadBytes(destination, 3));
  CHECK(oversized.error() == CacheFileError::kRecordTooLarge);

  limits.max_record_bytes = 5;
  BoundedRecordReader truncated(reinterpret_cast<const uint8_t*>(bytes), sizeof(bytes), limits);
  CHECK(!truncated.ReadBytes(destination, 5));
  CHECK(truncated.error() == CacheFileError::kTruncatedRecord);
}

void TestBoundedFileIo(const std::filesystem::path& directory) {
  using rex::graphics::vulkan::CacheFileError;
  using rex::graphics::vulkan::CacheFileLimits;
  using rex::graphics::vulkan::QuarantineFile;
  using rex::graphics::vulkan::ReadBoundedFile;
  using rex::graphics::vulkan::WriteFileAtomic;

  const std::filesystem::path path = directory / "cache.bin";
  const std::vector<uint8_t> bytes = {1, 2, 3, 4, 5, 6, 7, 8};
  CacheFileLimits limits;
  CHECK(WriteFileAtomic(path, bytes.data(), bytes.size(), limits));

  CacheFileError error = CacheFileError::kNone;
  auto loaded = ReadBoundedFile(path, limits, error);
  CHECK(loaded.has_value());
  CHECK(error == CacheFileError::kNone);
  CHECK(*loaded == bytes);

  limits.max_file_bytes = 4;
  loaded = ReadBoundedFile(path, limits, error);
  CHECK(!loaded.has_value());
  CHECK(error == CacheFileError::kFileTooLarge);
  CHECK(!WriteFileAtomic(path, bytes.data(), bytes.size(), limits));

  const std::filesystem::path quarantine_path = directory / "quarantine.bin";
  CHECK(WriteFileAtomic(quarantine_path, bytes.data(), bytes.size(), CacheFileLimits{}));
  auto quarantined = QuarantineFile(quarantine_path);
  CHECK(!quarantined.empty());
  CHECK(!std::filesystem::exists(quarantine_path));
  CHECK(std::filesystem::exists(quarantined));
  CHECK(WriteFileAtomic(quarantine_path, bytes.data(), bytes.size(), CacheFileLimits{}));
  auto quarantined_again = QuarantineFile(quarantine_path);
  CHECK(quarantined_again != quarantined);
  CHECK(std::filesystem::exists(quarantined_again));
}

struct TestRecord {
  uint64_t key;
  uint32_t value;
};

struct TestRecordKey {
  uint64_t operator()(const TestRecord& record) const { return record.key; }
};

using TestAdmission = rex::graphics::vulkan::BoundedPipelineAdmission<TestRecord, TestRecordKey>;

void TestCompactionKeepsLastRecords() {
  const std::vector<TestRecord> records = {
      {1, 10}, {2, 20}, {1, 11}, {3, 30}, {2, 21},
  };
  auto compacted = rex::graphics::vulkan::CompactLastRecords(
      records, [](const TestRecord& record) { return record.key; });
  CHECK(compacted.size() == 3);
  CHECK(compacted[0].key == 1);
  CHECK(compacted[0].value == 11);
  CHECK(compacted[1].key == 3);
  CHECK(compacted[1].value == 30);
  CHECK(compacted[2].key == 2);
  CHECK(compacted[2].value == 21);
}

void TestAdmissionBoundsAndPromotion() {
  TestAdmission admission(2);
  CHECK(admission.Enqueue({1, 10}, 1, false) ==
        rex::graphics::vulkan::PipelineAdmissionResult::kQueued);
  CHECK(admission.Enqueue({2, 20}, 1, false) ==
        rex::graphics::vulkan::PipelineAdmissionResult::kQueued);
  CHECK(admission.Enqueue({3, 30}, 0, true) ==
        rex::graphics::vulkan::PipelineAdmissionResult::kQueued);
  CHECK(admission.stats().dropped_speculative == 1);
  CHECK(admission.stats().outstanding() == 2);

  TestRecord begun{};
  CHECK(admission.Begin(begun));
  CHECK(begun.key == 3);
  CHECK(admission.Complete(begun));
  CHECK(admission.stats().active == 0);
  CHECK(admission.stats().completed == 1);

  CHECK(admission.Enqueue({4, 40}, 0, true) ==
        rex::graphics::vulkan::PipelineAdmissionResult::kQueued);
  CHECK(admission.stats().dropped_speculative == 2);
  TestRecord published{};
  CHECK(admission.Publish({3, 30}, published));
  CHECK(published.key == 3);
  CHECK(admission.stats().outstanding() == 1);
}

void TestAdmissionDedupAndFailure() {
  TestAdmission admission(1);
  CHECK(admission.Enqueue({1, 10}, 1, false) ==
        rex::graphics::vulkan::PipelineAdmissionResult::kQueued);
  CHECK(admission.Enqueue({1, 11}, 5, true) ==
        rex::graphics::vulkan::PipelineAdmissionResult::kPromoted);
  CHECK(admission.Enqueue({1, 12}, 5, true) ==
        rex::graphics::vulkan::PipelineAdmissionResult::kAlreadyPresent);

  TestRecord begun{};
  CHECK(admission.Begin(begun));
  CHECK(begun.key == 1);
  CHECK(admission.Enqueue({2, 20}, 1, true) ==
        rex::graphics::vulkan::PipelineAdmissionResult::kRejectedFull);
  CHECK(admission.Fail(begun));
  CHECK(admission.stats().outstanding() == 0);
  CHECK(admission.stats().failed == 1);
  CHECK(admission.Enqueue({2, 20}, 1, true) ==
        rex::graphics::vulkan::PipelineAdmissionResult::kQueued);
}

void TestAdmissionPriorityAndCompletedProtection() {
  TestAdmission admission(3);
  CHECK(admission.Enqueue({1, 10}, 9, false) ==
        rex::graphics::vulkan::PipelineAdmissionResult::kQueued);
  CHECK(admission.Enqueue({2, 20}, 0, true) ==
        rex::graphics::vulkan::PipelineAdmissionResult::kQueued);
  CHECK(admission.Enqueue({3, 30}, 5, true) ==
        rex::graphics::vulkan::PipelineAdmissionResult::kQueued);

  TestRecord begun{};
  CHECK(admission.Begin(begun));
  CHECK(begun.key == 3);
  CHECK(admission.Complete(begun));
  CHECK(admission.Enqueue({4, 40}, 1, true) ==
        rex::graphics::vulkan::PipelineAdmissionResult::kQueued);
  CHECK(admission.stats().dropped_speculative == 1);
  CHECK(admission.stats().completed == 1);
}

void TestPublishedValueLifecycle() {
  rex::graphics::PublishedValue<int> ready;
  CHECK(ready.Load()->status == rex::graphics::PublishedValue<int>::Status::kPending);
  ready.Publish(42);
  auto snapshot = ready.Load();
  CHECK(snapshot->status == rex::graphics::PublishedValue<int>::Status::kReady);
  CHECK(snapshot->value.has_value());
  CHECK(*snapshot->value == 42);
  ready.Publish(99);
  ready.Fail();
  snapshot = ready.Load();
  CHECK(snapshot->status == rex::graphics::PublishedValue<int>::Status::kReady);
  CHECK(*snapshot->value == 42);

  rex::graphics::PublishedValue<int> failed;
  failed.Fail();
  failed.Publish(7);
  snapshot = failed.Load();
  CHECK(snapshot->status == rex::graphics::PublishedValue<int>::Status::kFailed);
  CHECK(!snapshot->value.has_value());
}

void TestConcurrentPublication() {
  constexpr uint32_t kElementCount = 100000;
  rex::graphics::PublishedValue<std::vector<uint32_t>> published;
  std::atomic<bool> start{false};
  std::atomic<int> failures{0};
  std::vector<std::thread> readers;
  for (int i = 0; i < 4; ++i) {
    readers.emplace_back([&]() {
      while (!start.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      for (int iteration = 0; iteration < 100000; ++iteration) {
        auto snapshot = published.Load();
        if (snapshot->status == rex::graphics::PublishedValue<std::vector<uint32_t>>::Status::kReady) {
          if (!snapshot->value || snapshot->value->size() != kElementCount ||
              snapshot->value->front() != 0 || snapshot->value->back() != kElementCount - 1) {
            failures.fetch_add(1, std::memory_order_relaxed);
          }
          return;
        }
        if (snapshot->status != rex::graphics::PublishedValue<std::vector<uint32_t>>::Status::kPending) {
          failures.fetch_add(1, std::memory_order_relaxed);
          return;
        }
        std::this_thread::yield();
      }
      failures.fetch_add(1, std::memory_order_relaxed);
    });
  }
  start.store(true, std::memory_order_release);
  std::vector<uint32_t> value(kElementCount);
  for (uint32_t i = 0; i < kElementCount; ++i) {
    value[i] = i;
  }
  published.Publish(std::move(value));
  for (auto& reader : readers) {
    reader.join();
  }
  CHECK(failures.load(std::memory_order_relaxed) == 0);
}

void TestBaselineSampleSummaries() {
  using rex::core::SummarizeSamples;
  std::vector<double> samples;
  for (double value = 1.0; value <= 100.0; value += 1.0) {
    samples.push_back(value);
  }
  const auto summary = SummarizeSamples(samples);
  CHECK(summary.count == 100);
  CHECK(summary.p50 > 50.0 && summary.p50 < 51.0);
  CHECK(summary.p99 > 98.0 && summary.p99 < 100.0);
  CHECK(summary.max == 100.0);
  CHECK(SummarizeSamples({}).count == 0);
}

void TestBaselineSampleCap() {
  using rex::core::PushBoundedSample;
  std::vector<double> samples;
  for (double value = 0.0; value < 20.0; ++value) {
    PushBoundedSample(samples, 4, value);
  }
  CHECK(samples.size() == 4);
  CHECK(samples.front() == 16.0);
  CHECK(samples.back() == 19.0);
}

void TestCommandProcessorCallbackQueue() {
  rex::graphics::CommandProcessorCallbackQueue queue;
  CHECK(queue.Empty());
  int value = 0;
  queue.Push([&value]() { value = 1; });
  queue.Push([&value]() { value = value * 10 + 2; });
  CHECK(!queue.Empty());
  auto first = queue.Pop();
  CHECK(static_cast<bool>(first));
  if (first) {
    first();
  }
  auto second = queue.Pop();
  CHECK(static_cast<bool>(second));
  if (second) {
    second();
  }
  CHECK(value == 12);
  CHECK(queue.Empty());
  CHECK(!static_cast<bool>(queue.Pop()));
}

void TestConcurrentCommandProcessorCallbacks() {
  rex::graphics::CommandProcessorCallbackQueue queue;
  constexpr int kCallbackCount = 20000;
  std::atomic<int> sum{0};
  std::thread producer([&queue, &sum]() {
    for (int i = 0; i < kCallbackCount; ++i) {
      queue.Push([&sum, i]() { sum.fetch_add(i, std::memory_order_relaxed); });
    }
  });
  std::thread consumer([&queue]() {
    for (int i = 0; i < kCallbackCount; ++i) {
      while (true) {
        auto callback = queue.Pop();
        if (callback) {
          callback();
          break;
        }
        std::this_thread::yield();
      }
    }
  });
  producer.join();
  consumer.join();
  CHECK(queue.Empty());
  CHECK(sum.load(std::memory_order_relaxed) == kCallbackCount * (kCallbackCount - 1) / 2);
}

void TestCommandProcessorWaitPolicy() {
  const rex::graphics::CommandProcessorWaitPolicy defaults;
  CHECK(!defaults.untimed);
  CHECK(defaults.spin_count == 500);
  CHECK(!defaults.ShouldBlock(0));
  CHECK(!defaults.ShouldBlock(500));
  CHECK(defaults.ShouldBlock(501));
  CHECK(defaults.ShouldYield());
  CHECK(defaults.WaitTimeout() == std::chrono::milliseconds(5));

  const rex::graphics::CommandProcessorWaitPolicy treatment{true, 0};
  CHECK(treatment.untimed);
  CHECK(treatment.ShouldBlock(0));
  CHECK(!treatment.ShouldYield());
  CHECK(treatment.WaitTimeout() == std::chrono::milliseconds::max());

  const rex::graphics::CommandProcessorWaitPolicy custom{false, 2};
  CHECK(!custom.ShouldBlock(2));
  CHECK(custom.ShouldBlock(3));

  const rex::graphics::CommandProcessorWaitPolicy wait_first{false, 0};
  CHECK(!wait_first.ShouldBlock(0));
  CHECK(wait_first.ShouldBlock(1));
  CHECK(wait_first.ShouldYield());
  CHECK(wait_first.WaitTimeout() == std::chrono::milliseconds(5));
}

void TestCommandProcessorWorkPredicate() {
  using rex::graphics::HasCommandProcessorWork;
  using rex::graphics::kCommandProcessorInvalidWriteIndex;
  CHECK(!HasCommandProcessorWork(true, false, 7, 7));
  CHECK(HasCommandProcessorWork(true, false, 8, 7));
  CHECK(HasCommandProcessorWork(true, true, 7, 7));
  CHECK(HasCommandProcessorWork(false, false, 7, 7));
  CHECK(!HasCommandProcessorWork(true, false, kCommandProcessorInvalidWriteIndex, 7));
}

void TestTransferRenderPassReusePredicate() {
  using rex::graphics::vulkan::CanReuseTransferRenderPass;
  CHECK(CanReuseTransferRenderPass(true, true, true, true));
  CHECK(!CanReuseTransferRenderPass(false, true, true, true));
  CHECK(!CanReuseTransferRenderPass(true, false, true, true));
  CHECK(!CanReuseTransferRenderPass(true, true, false, true));
  CHECK(!CanReuseTransferRenderPass(true, true, true, false));
}

void BenchmarkCacheRecords() {
  constexpr size_t kRecordCount = 200000;
  std::vector<TestRecord> records;
  records.reserve(kRecordCount);
  for (size_t i = 0; i < kRecordCount; ++i) {
    records.push_back({i % 50000, static_cast<uint32_t>(i)});
  }
  rex::graphics::vulkan::CacheFileLimits limits;
  limits.max_record_count = kRecordCount;
  limits.max_record_bytes = sizeof(TestRecord);
  constexpr int kIterations = 100;
  volatile uint64_t checksum = 0;
  const auto started = std::chrono::steady_clock::now();
  for (int iteration = 0; iteration < kIterations; ++iteration) {
    rex::graphics::vulkan::BoundedRecordReader reader(
        reinterpret_cast<const uint8_t*>(records.data()), records.size() * sizeof(TestRecord), limits);
    for (size_t i = 0; i < kRecordCount; ++i) {
      TestRecord record;
      if (!reader.Read(record)) {
        CHECK(false);
        return;
      }
      checksum = checksum + record.value;
    }
    auto compacted = rex::graphics::vulkan::CompactLastRecords(
        records, [](const TestRecord& record) { return record.key; });
    checksum = checksum + compacted.size();
  }
  const auto elapsed = std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - started)
                           .count();
  std::printf("cache benchmark: records=%zu iterations=%d elapsed_ms=%.2f checksum=%llu\n",
              kRecordCount, kIterations, elapsed, static_cast<unsigned long long>(checksum));
}

void BenchmarkPipelineAdmission() {
  constexpr size_t kJobCount = 2000000;
  constexpr size_t kCapacity = 4096;
  TestAdmission admission(kCapacity);
  volatile uint64_t checksum = 0;
  const auto started = std::chrono::steady_clock::now();
  for (size_t i = 0; i < kJobCount; ++i) {
    TestRecord record{i % 10000, static_cast<uint32_t>(i)};
    auto result = admission.Enqueue(record, static_cast<uint8_t>(i % 8), (i % 3) == 0);
    if (result == rex::graphics::vulkan::PipelineAdmissionResult::kRejectedFull) {
      CHECK(false);
      return;
    }
    TestRecord begun{};
    if (admission.Begin(begun)) {
      CHECK(admission.Complete(begun));
      TestRecord published{};
      CHECK(admission.Publish(begun, published));
      checksum = checksum + published.value;
    }
  }
  while (true) {
    TestRecord begun{};
    if (!admission.Begin(begun)) {
      break;
    }
    CHECK(admission.Complete(begun));
    TestRecord published{};
    CHECK(admission.Publish(begun, published));
    checksum = checksum + published.value;
  }
  const auto elapsed = std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - started)
                           .count();
  std::printf("admission benchmark: jobs=%zu capacity=%zu elapsed_ms=%.2f checksum=%llu\n",
              kJobCount, kCapacity, elapsed, static_cast<unsigned long long>(checksum));
}

void BenchmarkPublishedValue() {
  rex::graphics::PublishedValue<uint64_t> published;
  published.Publish(1);
  std::atomic<bool> start{false};
  std::atomic<uint64_t> checksum{0};
  std::vector<std::thread> readers;
  const auto started = std::chrono::steady_clock::now();
  for (int i = 0; i < 4; ++i) {
    readers.emplace_back([&]() {
      while (!start.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      uint64_t local = 0;
      for (int iteration = 0; iteration < 500000; ++iteration) {
        local += *published.Load()->value;
      }
      checksum.fetch_add(local, std::memory_order_relaxed);
    });
  }
  start.store(true, std::memory_order_release);
  for (auto& reader : readers) {
    reader.join();
  }
  const auto elapsed = std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - started)
                           .count();
  std::printf("publication benchmark: readers=4 loads=2000000 elapsed_ms=%.2f checksum=%llu\n",
              elapsed, static_cast<unsigned long long>(checksum.load(std::memory_order_relaxed)));
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 2 && std::string(argv[1]) == "--benchmark") {
    BenchmarkCacheRecords();
    BenchmarkPipelineAdmission();
    BenchmarkPublishedValue();
    return g_failed ? 1 : 0;
  }

  const std::filesystem::path directory =
      std::filesystem::temp_directory_path() / "borderlands-perf-policy-tests";
  std::error_code ec;
  std::filesystem::remove_all(directory, ec);
  std::filesystem::create_directories(directory, ec);
  CHECK(!ec);

  TestBoundedRecordReader();
  TestReaderRejectsOversizedAndTruncatedRecords();
  TestBoundedFileIo(directory);
  TestCompactionKeepsLastRecords();
  TestAdmissionBoundsAndPromotion();
  TestAdmissionDedupAndFailure();
  TestAdmissionPriorityAndCompletedProtection();
  TestPublishedValueLifecycle();
  TestConcurrentPublication();
  TestBaselineSampleSummaries();
  TestBaselineSampleCap();
  TestCommandProcessorCallbackQueue();
  TestConcurrentCommandProcessorCallbacks();
  TestCommandProcessorWaitPolicy();
  TestCommandProcessorWorkPredicate();
  TestTransferRenderPassReusePredicate();

  std::filesystem::remove_all(directory, ec);
  std::printf("%d passed, %d failed\n", g_passed, g_failed);
  return g_failed ? 1 : 0;
}

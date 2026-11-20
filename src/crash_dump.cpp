// borderlands - project-side crash dump writer.
//
// Windows Error Reporting is disabled machine-wide on this PC
// (HKLM\SOFTWARE\Microsoft\Windows\Windows Error Reporting\Disabled = 1), so
// WER LocalDumps never fires. This installs an unhandled-exception filter at
// startup that writes a minidump next to the exe:
//   <exe_dir>\crashdumps\borderlands_<yyyyMMdd-HHmmss>_<pid>_<tid>.dmp
// Set BORDERLANDS_FULLDUMP=1 for a full-memory dump (large: includes guest RAM).
// Only fires for exceptions nothing else handled; it then lets the process die
// as before (EXCEPTION_CONTINUE_SEARCH).

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dbghelp.h>

#include <cstdio>
#include <cwchar>
#include <iterator>

namespace {

using MiniDumpWriteDumpFn = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
                                          PMINIDUMP_EXCEPTION_INFORMATION,
                                          PMINIDUMP_USER_STREAM_INFORMATION,
                                          PMINIDUMP_CALLBACK_INFORMATION);

constexpr size_t kLongPathChars = 32768;
constexpr DWORD kCrashWaitMs = 60000;

MiniDumpWriteDumpFn g_write_dump = nullptr;
wchar_t g_dump_dir[kLongPathChars] = {};
// 0 = idle, 1 = one thread is writing the dump, 2 = dump attempt finished.
volatile LONG g_filter_state = 0;
bool g_full_dump = false;
LPTOP_LEVEL_EXCEPTION_FILTER g_previous = nullptr;

MINIDUMP_TYPE DumpType() {
  if (g_full_dump) {
    return static_cast<MINIDUMP_TYPE>(MiniDumpWithFullMemory | MiniDumpWithHandleData |
                                      MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules |
                                      MiniDumpWithFullMemoryInfo);
  }
  return static_cast<MINIDUMP_TYPE>(MiniDumpWithDataSegs | MiniDumpWithHandleData |
                                    MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules |
                                    MiniDumpWithIndirectlyReferencedMemory |
                                    MiniDumpWithProcessThreadData | MiniDumpWithFullMemoryInfo);
}

LONG WINAPI CrashFilter(EXCEPTION_POINTERS* info) {
  if (InterlockedCompareExchange(&g_filter_state, 1, 0) != 0) {
    // Another thread owns the dump. Wait briefly so the process does not exit
    // while MiniDumpWriteDump is mid-write; then defer to the previous filter.
    for (DWORD waited = 0; waited < kCrashWaitMs && g_filter_state != 2; waited += 10) {
      Sleep(10);
    }
    return g_previous ? g_previous(info) : EXCEPTION_CONTINUE_SEARCH;
  }

  if (g_write_dump && g_dump_dir[0]) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t name[96];
    const int name_len =
        _snwprintf_s(name, _TRUNCATE, L"borderlands_%04u%02u%02u-%02u%02u%02u_%lu_%lu.dmp",
                     st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                     GetCurrentProcessId(), GetCurrentThreadId());
    wchar_t path[kLongPathChars];
    if (name_len > 0) {
      if (_snwprintf_s(path, _TRUNCATE, L"%s\\%s", g_dump_dir, name) > 0) {
        HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
          MINIDUMP_EXCEPTION_INFORMATION mei = {};
          mei.ThreadId = GetCurrentThreadId();
          mei.ExceptionPointers = info;
          mei.ClientPointers = FALSE;
          if (!g_write_dump(GetCurrentProcess(), GetCurrentProcessId(), file, DumpType(), &mei,
                            nullptr, nullptr)) {
            OutputDebugStringW(L"[borderlands] MiniDumpWriteDump failed\n");
          }
          CloseHandle(file);
        }
      }
    }
  }

  InterlockedExchange(&g_filter_state, 2);
  return g_previous ? g_previous(info) : EXCEPTION_CONTINUE_SEARCH;
}

struct CrashDumpInstaller {
  CrashDumpInstaller() {
    HMODULE dbghelp = LoadLibraryW(L"dbghelp.dll");
    if (!dbghelp) {
      return;
    }
    g_write_dump =
        reinterpret_cast<MiniDumpWriteDumpFn>(GetProcAddress(dbghelp, "MiniDumpWriteDump"));
    if (!g_write_dump) {
      FreeLibrary(dbghelp);
      return;
    }

    DWORD n = GetModuleFileNameW(nullptr, g_dump_dir,
                                 static_cast<DWORD>(std::size(g_dump_dir)));
    if (n == 0 || n >= std::size(g_dump_dir)) {
      FreeLibrary(dbghelp);
      g_write_dump = nullptr;
      return;
    }
    wchar_t* slash = wcsrchr(g_dump_dir, L'\\');
    if (!slash) {
      FreeLibrary(dbghelp);
      g_write_dump = nullptr;
      return;
    }
    *slash = L'\0';
    const size_t base_len = wcslen(g_dump_dir);
    if (base_len + 12 > std::size(g_dump_dir)) {
      FreeLibrary(dbghelp);
      g_write_dump = nullptr;
      return;
    }
    wcscat_s(g_dump_dir, L"\\crashdumps");
    CreateDirectoryW(g_dump_dir, nullptr);

    wchar_t full[8] = {};
    g_full_dump = GetEnvironmentVariableW(L"BORDERLANDS_FULLDUMP", full,
                                          static_cast<DWORD>(std::size(full))) > 0 &&
                  full[0] == L'1';
    g_previous = SetUnhandledExceptionFilter(CrashFilter);
  }
};

CrashDumpInstaller g_crash_dump_installer;

}  // namespace
#endif  // _WIN32

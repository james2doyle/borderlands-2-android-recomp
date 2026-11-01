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

namespace {

using MiniDumpWriteDumpFn = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
                                          PMINIDUMP_EXCEPTION_INFORMATION,
                                          PMINIDUMP_USER_STREAM_INFORMATION,
                                          PMINIDUMP_CALLBACK_INFORMATION);

MiniDumpWriteDumpFn g_write_dump = nullptr;
wchar_t g_dump_dir[MAX_PATH] = {};
volatile LONG g_in_filter = 0;
LPTOP_LEVEL_EXCEPTION_FILTER g_previous = nullptr;

LONG WINAPI CrashFilter(EXCEPTION_POINTERS* info) {
  if (InterlockedExchange(&g_in_filter, 1) == 0 && g_write_dump) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t path[MAX_PATH];
    _snwprintf_s(path, _TRUNCATE, L"%s\\borderlands_%04u%02u%02u-%02u%02u%02u_%lu_%lu.dmp",
                 g_dump_dir, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                 GetCurrentProcessId(), GetCurrentThreadId());
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
      MINIDUMP_EXCEPTION_INFORMATION mei = {};
      mei.ThreadId = GetCurrentThreadId();
      mei.ExceptionPointers = info;
      mei.ClientPointers = FALSE;
      wchar_t full[8] = {};
      bool want_full = GetEnvironmentVariableW(L"BORDERLANDS_FULLDUMP", full, 8) > 0 &&
                       full[0] == L'1';
      MINIDUMP_TYPE type = want_full
          ? static_cast<MINIDUMP_TYPE>(MiniDumpWithFullMemory | MiniDumpWithHandleData |
                                       MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules |
                                       MiniDumpWithFullMemoryInfo)
          : static_cast<MINIDUMP_TYPE>(MiniDumpWithDataSegs | MiniDumpWithHandleData |
                                       MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules |
                                       MiniDumpWithIndirectlyReferencedMemory |
                                       MiniDumpWithProcessThreadData |
                                       MiniDumpWithFullMemoryInfo);
      g_write_dump(GetCurrentProcess(), GetCurrentProcessId(), file, type, &mei, nullptr,
                   nullptr);
      CloseHandle(file);
    }
  }
  if (g_previous) {
    return g_previous(info);
  }
  return EXCEPTION_CONTINUE_SEARCH;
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
      return;
    }
    DWORD n = GetModuleFileNameW(nullptr, g_dump_dir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
      return;
    }
    wchar_t* slash = wcsrchr(g_dump_dir, L'\\');
    if (!slash) {
      return;
    }
    *slash = L'\0';
    wcscat_s(g_dump_dir, L"\\crashdumps");
    CreateDirectoryW(g_dump_dir, nullptr);
    g_previous = SetUnhandledExceptionFilter(CrashFilter);
  }
};

CrashDumpInstaller g_crash_dump_installer;

}  // namespace
#endif  // _WIN32

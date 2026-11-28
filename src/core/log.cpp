#include "core/log.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>

#include "core/paths.h"
#include "core/win.h"

#include <dbghelp.h>

namespace fsc {
namespace {

std::mutex g_mutex;
std::string g_path;
bool g_ready = false;

std::string log_directory() { return paths::data_dir(); }

std::string timestamp() {
  SYSTEMTIME time{};
  GetLocalTime(&time);
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d.%03d", time.wHour, time.wMinute,
                time.wSecond, time.wMilliseconds);
  return buffer;
}

void rotate_if_needed() {
  FILE* file = nullptr;
  if (fopen_s(&file, g_path.c_str(), "rb") == 0 && file) {
    _fseeki64(file, 0, SEEK_END);
    const long long size = _ftelli64(file);
    fclose(file);
    if (size > 4 * 1024 * 1024) {
      const std::string backup = g_path + ".1";
      DeleteFileA(backup.c_str());
      MoveFileA(g_path.c_str(), backup.c_str());
    }
  }
}

LONG WINAPI crash_handler(EXCEPTION_POINTERS* info) {
  log_msg("*** unhandled exception code=0x%08lX address=%p ***",
          info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionCode : 0,
          info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionAddress : nullptr);

  // Symbolised stack for the exception context.
  HANDLE process = GetCurrentProcess();
  HANDLE thread = GetCurrentThread();
  SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
  SymInitialize(process, nullptr, TRUE);

  CONTEXT context = info ? *info->ContextRecord : CONTEXT{};
  STACKFRAME64 frame{};
  // The CONTEXT field names and the machine type differ per architecture:
  // x64 uses Rip/Rbp/Rsp, ARM64 uses Pc/Fp/Sp. Getting this wrong is a
  // compile error on the other architecture, so branch on the target.
#if defined(_M_ARM64) || defined(__aarch64__)
  const DWORD machine = IMAGE_FILE_MACHINE_ARM64;
  frame.AddrPC.Offset = context.Pc;
  frame.AddrPC.Mode = AddrModeFlat;
  frame.AddrFrame.Offset = context.Fp;
  frame.AddrFrame.Mode = AddrModeFlat;
  frame.AddrStack.Offset = context.Sp;
  frame.AddrStack.Mode = AddrModeFlat;
#elif defined(_M_IX86) || defined(__i386__)
  const DWORD machine = IMAGE_FILE_MACHINE_I386;
  frame.AddrPC.Offset = context.Eip;
  frame.AddrPC.Mode = AddrModeFlat;
  frame.AddrFrame.Offset = context.Ebp;
  frame.AddrFrame.Mode = AddrModeFlat;
  frame.AddrStack.Offset = context.Esp;
  frame.AddrStack.Mode = AddrModeFlat;
#else
  const DWORD machine = IMAGE_FILE_MACHINE_AMD64;
  frame.AddrPC.Offset = context.Rip;
  frame.AddrPC.Mode = AddrModeFlat;
  frame.AddrFrame.Offset = context.Rbp;
  frame.AddrFrame.Mode = AddrModeFlat;
  frame.AddrStack.Offset = context.Rsp;
  frame.AddrStack.Mode = AddrModeFlat;
#endif

  for (int depth = 0; depth < 40; ++depth) {
    if (!StackWalk64(machine, process, thread, &frame, &context, nullptr,
                     SymFunctionTableAccess64, SymGetModuleBase64, nullptr)) {
      break;
    }
    if (!frame.AddrPC.Offset) break;

    char symbol_buffer[sizeof(SYMBOL_INFO) + 256] = {};
    auto* symbol = reinterpret_cast<SYMBOL_INFO*>(symbol_buffer);
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol->MaxNameLen = 255;
    DWORD64 displacement = 0;
    const char* name = "<unknown>";
    if (SymFromAddr(process, frame.AddrPC.Offset, &displacement, symbol)) name = symbol->Name;

    IMAGEHLP_LINE64 line{};
    line.SizeOfStruct = sizeof(line);
    DWORD line_displacement = 0;
    if (SymGetLineFromAddr64(process, frame.AddrPC.Offset, &line_displacement, &line)) {
      log_msg("  #%02d %p %s  (%s:%lu)", depth, reinterpret_cast<void*>(frame.AddrPC.Offset), name,
              line.FileName, line.LineNumber);
    } else {
      log_msg("  #%02d %p %s", depth, reinterpret_cast<void*>(frame.AddrPC.Offset), name);
    }
  }
  SymCleanup(process);
  return EXCEPTION_EXECUTE_HANDLER;
}

}  // namespace

void log_init() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_ready) return;
  CreateDirectoryA(log_directory().c_str(), nullptr);
  g_path = log_directory() + "\\fsc.log";
  rotate_if_needed();
  FILE* file = nullptr;
  if (fopen_s(&file, g_path.c_str(), "ab") == 0 && file) {
    fclose(file);
    g_ready = true;
  }
}

void log_msg(const char* format, ...) {
  if (!g_ready) log_init();
  if (!g_ready) return;

  char message[2048];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);

  std::lock_guard<std::mutex> lock(g_mutex);
  FILE* file = nullptr;
  if (fopen_s(&file, g_path.c_str(), "ab") != 0 || !file) return;
  std::fprintf(file, "[%s tid=%lu] %s\n", timestamp().c_str(), GetCurrentThreadId(), message);
  fclose(file);  // line buffered by hand so a crash keeps everything written
}

void log_install_crash_handler() {
  SetUnhandledExceptionFilter(crash_handler);
}

}  // namespace fsc

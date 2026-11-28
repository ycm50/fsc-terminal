// Lightweight file logger used by the debug build (and always on: the file is
// tiny and it is the only record we have when a GUI app dies silently).
//
// Log: %APPDATA%\fsc\fsc.log  (rolls over at 4 MB)
#pragma once

namespace fsc {

// Opens the log file. Safe to call more than once.
void log_init();

// printf style; appends one timestamped, thread-tagged line and flushes.
void log_msg(const char* format, ...);

// Dumps the current call stack (symbolised by addr2line when available).
void log_install_crash_handler();

}  // namespace fsc

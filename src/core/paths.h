// Where the program keeps its data. One place decides, everybody asks here.
#pragma once

#include <string>

namespace fsc::paths {

// Directory holding servers.json / settings.json / vault.key / keys / fsc.log.
//
// Default: <directory of the running exe>\data — copy the folder anywhere and
// the data follows. Falls back to %APPDATA%\fsc only when the exe folder is not
// writable (installed read-only by someone else).
const std::string& data_dir();

// Overrides the data directory (used by tests and by --data-dir). Empty resets
// to the default resolution. Must run before the first data_dir().
void set_data_dir(const std::string& dir);

// <exe dir>; empty when the module path cannot be read.
std::string exe_dir();

}  // namespace fsc::paths

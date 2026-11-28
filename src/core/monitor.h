// Parses /proc/stat, /proc/meminfo, /proc/net/dev, df output and uptime into a
// HostSample. Kept free of libssh2 so it can be unit tested.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/models.h"

namespace fsc {

struct CpuTimes {
  uint64_t user = 0, nice = 0, system = 0, idle = 0, iowait = 0, irq = 0, softirq = 0, steal = 0;
  uint64_t total() const { return user + nice + system + idle + iowait + irq + softirq + steal; }
  uint64_t busy() const { return total() - idle - iowait; }
};

struct NetCounters {
  uint64_t rx_bytes = 0;
  uint64_t tx_bytes = 0;
};

// Raw snapshot used to compute rates between two samples.
struct MonitorState {
  CpuTimes cpu;
  NetCounters net;
  int64_t timestamp_ms = 0;
  bool primed = false;
};

class MonitorParser {
 public:
  // Each call feeds one snapshot. Returns false when the input was unusable.
  static bool parse_cpu(const std::string& proc_stat, CpuTimes* out);
  static bool parse_meminfo(const std::string& meminfo, uint64_t* total, uint64_t* available,
                            uint64_t* swap_total, uint64_t* swap_free);
  static bool parse_netdev(const std::string& netdev, NetCounters* out);
  static bool parse_df(const std::string& df_output, uint64_t* total, uint64_t* used);
  static bool parse_uptime_text(const std::string& uptime_output, char* out, size_t size);
  static bool parse_loadavg(const std::string& loadavg, double* load1, double* load5,
                            double* load15);
  static bool parse_os_release_text(const std::string& text, char* out, size_t size);
  // IP: first global IPv4 of the host (hostname -I or ip route fallback).
  static bool parse_ip(const std::string& text, char* out, size_t size);
  // Disk table: "mount<TAB>total_kb<TAB>avail_kb" per line, at most `capacity`.
  static int parse_disk_table(const std::string& df_output, DiskEntry* out, int capacity);
  // Process list: "cpu mem command" per line.
  static int parse_processes(const std::string& ps_output, ProcessEntry* out, int capacity);

  // Combines a fresh reading with the previous state, filling cpu/net rates.
  static void apply(MonitorState* state, const CpuTimes& cpu, const NetCounters& net,
                    int64_t timestamp_ms, HostSample* sample);

  // The shell snippet the client runs remotely; one command, no pty.
  static const char* sample_command();
};

}  // namespace fsc

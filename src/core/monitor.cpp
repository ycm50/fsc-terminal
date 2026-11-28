#include <vector>
#include "core/monitor.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace fsc {
namespace {

std::vector<std::string> split_lines(const std::string& text) {
  std::vector<std::string> lines;
  std::string current;
  for (char ch : text) {
    if (ch == '\n') {
      if (!current.empty() && current.back() == '\r') current.pop_back();
      lines.push_back(current);
      current.clear();
    } else {
      current.push_back(ch);
    }
  }
  if (!current.empty()) lines.push_back(current);
  return lines;
}

bool starts_with(const std::string& text, const char* prefix) {
  return text.rfind(prefix, 0) == 0;
}

}  // namespace

bool MonitorParser::parse_ip(const std::string& text, char* out, size_t size) {
  // "hostname -I" prints all addresses on one line; take the first global IPv4.
  size_t start = 0;
  while (start < text.size()) {
    size_t end = start;
    while (end < text.size() && text[end] != ' ' && text[end] != '\n' && text[end] != '\t') ++end;
    const std::string candidate = text.substr(start, end - start);
    if (!candidate.empty() && candidate != "127.0.0.1" &&
        candidate.find(':') == std::string::npos) {
      std::snprintf(out, size, "%s", candidate.c_str());
      return true;
    }
    start = end + 1;
  }
  return false;
}

int MonitorParser::parse_disk_table(const std::string& df_output, DiskEntry* out, int capacity) {
  int count = 0;
  for (const auto& line : split_lines(df_output)) {
    if (count >= capacity) break;
    if (line.empty() || starts_with(line, "#") || starts_with(line, "Filesystem")) continue;
    // Two shapes are accepted:
    //   "<mount> <total_kb> <avail_kb>"          (compact, older command)
    //   "<fs> <1k-blocks> <used> <avail> <cap> <mount>"  (raw `df -kP` output)
    char mount[48] = {};
    unsigned long long total_kb = 0, avail_kb = 0;
    {
      char filesystem[64] = {};
      char capacity[16] = {};
      unsigned long long used_kb = 0;
      const int fields = std::sscanf(line.c_str(), "%63s %llu %llu %llu %15s %47s", filesystem,
                                     &total_kb, &used_kb, &avail_kb, capacity, mount);
      if (fields < 6) {
        if (std::sscanf(line.c_str(), "%47s %llu %llu", mount, &total_kb, &avail_kb) != 3) continue;
      }
    }
    if (mount[0] != '/') continue;
    // Keep every real mount point (tmpfs included, like FinalShell), but drop the
    // single-file bind mounts that say nothing about capacity.
    static const char* const kSkip[] = {"/dev/tty", "/dev/pts", "/dev/lxd",
                                        "/dev/.lxd-mounts", "/proc", "/sys"};
    bool skip = false;
    for (const char* prefix : kSkip) {
      const size_t length = std::strlen(prefix);
      if (std::strncmp(mount, prefix, length) == 0 &&
          (mount[length] == '\0' || mount[length] == '/')) {
        skip = true;
        break;
      }
    }
    if (skip) continue;
    std::snprintf(out[count].mount, sizeof(out[count].mount), "%s", mount);
    out[count].total = total_kb * 1024ULL;
    out[count].available = avail_kb * 1024ULL;
    ++count;
  }
  // Largest volume first, so the root partition leads the table.
  for (int i = 1; i < count; ++i) {
    DiskEntry key = out[i];
    int j = i - 1;
    while (j >= 0 && out[j].total < key.total) {
      out[j + 1] = out[j];
      --j;
    }
    out[j + 1] = key;
  }
  return count;
}

int MonitorParser::parse_processes(const std::string& ps_output, ProcessEntry* out, int capacity) {
  int count = 0;
  for (const auto& line : split_lines(ps_output)) {
    if (count >= capacity) break;
    if (line.empty() || starts_with(line, "CPU") || starts_with(line, "  PID")) continue;
    float cpu = 0, mem = 0;
    char command[40] = {};
    if (std::sscanf(line.c_str(), "%f %f %39s", &cpu, &mem, command) != 3) continue;
    std::snprintf(out[count].command, sizeof(out[count].command), "%s", command);
    out[count].cpu = cpu;
    out[count].mem = mem;
    ++count;
  }
  return count;
}

const char* MonitorParser::sample_command() {
  return
      "LANG=C; echo '#CPU'; head -n1 /proc/stat; "
      "echo '#MEM'; grep -E '^(MemTotal|MemAvailable|MemFree|SwapTotal|SwapFree|Buffers|Cached):' "
      "/proc/meminfo; "
      "echo '#NET'; grep -v 'Inter-|face' /proc/net/dev | grep -E ':' ; "
      "echo '#DF'; df -kP 2>/dev/null; "
      "echo '#UP'; cat /proc/uptime 2>/dev/null; uptime 2>/dev/null; "
      "echo '#LOAD'; cat /proc/loadavg 2>/dev/null; "
      "echo '#PROC'; ls /proc | grep -c '^[0-9]*$'; "
      "echo '#OS'; cat /etc/os-release 2>/dev/null | grep -E '^PRETTY_NAME=' | head -n1; "
      "echo '#IP'; (hostname -I 2>/dev/null || ip -4 -o addr show scope global 2>/dev/null | awk "
      "'{print $4}' | cut -d/ -f1) | head -n1; "
      "echo '#HOST'; hostname 2>/dev/null; "
      "echo '#DISK'; df -kP 2>/dev/null | head -n 12; "
      // -eo with explicit sort: busybox ps lacks --sort, so try both forms.
      "echo '#PS'; (ps -eo pcpu,pmem,comm --sort=-pcpu 2>/dev/null || "
      "ps -eo pcpu,pmem,comm 2>/dev/null | sort -k1 -nr) | head -n 6";
}

bool MonitorParser::parse_cpu(const std::string& proc_stat, CpuTimes* out) {
  std::istringstream stream(proc_stat);
  std::string token;
  stream >> token;  // "cpu"
  if (token != "cpu") return false;
  uint64_t values[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  for (int i = 0; i < 8 && (stream >> values[i]); ++i) {
  }
  out->user = values[0];
  out->nice = values[1];
  out->system = values[2];
  out->idle = values[3];
  out->iowait = values[4];
  out->irq = values[5];
  out->softirq = values[6];
  out->steal = values[7];
  return true;
}

bool MonitorParser::parse_meminfo(const std::string& meminfo, uint64_t* total, uint64_t* available,
                                  uint64_t* swap_total, uint64_t* swap_free) {
  uint64_t mem_total = 0, mem_available = 0, mem_free = 0, buffers = 0, cached = 0;
  uint64_t swap_t = 0, swap_f = 0;
  for (const auto& line : split_lines(meminfo)) {
    char key[64] = {0};
    unsigned long long value = 0;
    if (std::sscanf(line.c_str(), "%63[^:]: %llu", key, &value) != 2) continue;
    const std::string name(key);
    if (name == "MemTotal") mem_total = value * 1024ULL;
    else if (name == "MemAvailable") mem_available = value * 1024ULL;
    else if (name == "MemFree") mem_free = value * 1024ULL;
    else if (name == "Buffers") buffers = value * 1024ULL;
    else if (name == "Cached") cached = value * 1024ULL;
    else if (name == "SwapTotal") swap_t = value * 1024ULL;
    else if (name == "SwapFree") swap_f = value * 1024ULL;
  }
  if (mem_total == 0) return false;
  if (mem_available == 0) mem_available = mem_free + buffers + cached;
  *total = mem_total;
  *available = mem_available;
  *swap_total = swap_t;
  *swap_free = swap_f;
  return true;
}

bool MonitorParser::parse_netdev(const std::string& netdev, NetCounters* out) {
  uint64_t rx = 0, tx = 0;
  bool any = false;
  for (const auto& line : split_lines(netdev)) {
    const size_t colon = line.find(':');
    if (colon == std::string::npos) continue;
    std::string name = line.substr(0, colon);
    while (!name.empty() && name.front() == ' ') name.erase(name.begin());
    if (name == "lo") continue;
    std::istringstream stream(line.substr(colon + 1));
    unsigned long long a = 0, b = 0;
    if (!(stream >> a)) continue;
    // bytes, packets, errs, drop, fifo, frame, compressed, multicast
    for (int i = 0; i < 7 && (stream >> b); ++i) {
    }
    unsigned long long tx_bytes = 0;
    if (!(stream >> tx_bytes)) tx_bytes = 0;
    rx += a;
    tx += tx_bytes;
    any = true;
  }
  if (!any) return false;
  out->rx_bytes = rx;
  out->tx_bytes = tx;
  return true;
}

bool MonitorParser::parse_df(const std::string& df_output, uint64_t* total, uint64_t* used) {
  // Handles both GNU df (device first) and busybox df (overlayfs/rootfs devices),
  // ignores virtual file systems and double counted loop mounts.
  uint64_t sum_total = 0, sum_used = 0;
  bool any = false;
  for (const auto& line : split_lines(df_output)) {
    if (line.empty() || starts_with(line, "Filesystem")) continue;
    char device[512] = {0};
    char mount[512] = {0};
    char capacity[32] = {0};
    unsigned long long blocks = 0, used_blocks = 0, available = 0;
    if (std::sscanf(line.c_str(), "%511s %llu %llu %llu %31s %511s", device, &blocks,
                    &used_blocks, &available, capacity, mount) != 6) {
      // busybox may print the mount point only when it has no spaces; fall back
      // to the 4 numeric columns and treat the row as root when device is /dev/*.
      mount[0] = '\0';
      if (std::sscanf(line.c_str(), "%511s %llu %llu %llu", device, &blocks, &used_blocks,
                      &available) != 4) {
        continue;
      }
    }
    if (mount[0] != '/' && std::strncmp(device, "/dev/", 5) != 0) continue;
    if (std::strncmp(device, "/dev/loop", 9) == 0) continue;
    // Virtual file systems carry no real capacity; overlayfs is the root of
    // many container/immutable distros (Alpine) so it must be counted.
    if (std::strstr(device, "tmpfs") || std::strstr(device, "devtmpfs") ||
        std::strstr(device, "shm") || std::strstr(device, "none") ||
        std::strstr(device, "proc") || std::strstr(device, "sysfs")) {
      continue;
    }
    sum_total += blocks * 1024ULL;
    sum_used += used_blocks * 1024ULL;
    any = true;
  }
  if (!any) return false;
  *total = sum_total;
  *used = sum_used;
  return true;
}

bool MonitorParser::parse_uptime_text(const std::string& uptime_output, char* out, size_t size) {
  double seconds = 0;
  if (std::sscanf(uptime_output.c_str(), "%lf", &seconds) != 1) return false;
  const int days = static_cast<int>(seconds / 86400.0);
  const int hours = static_cast<int>((seconds - days * 86400.0) / 3600.0);
  const int minutes = static_cast<int>((seconds - days * 86400.0 - hours * 3600.0) / 60.0);
  if (days > 0) {
    std::snprintf(out, size, "%d 天 %d 小时 %d 分", days, hours, minutes);
  } else if (hours > 0) {
    std::snprintf(out, size, "%d 小时 %d 分", hours, minutes);
  } else {
    std::snprintf(out, size, "%d 分", minutes);
  }
  return true;
}

bool MonitorParser::parse_loadavg(const std::string& loadavg, double* load1, double* load5,
                                  double* load15) {
  return std::sscanf(loadavg.c_str(), "%lf %lf %lf", load1, load5, load15) == 3;
}

bool MonitorParser::parse_os_release_text(const std::string& text, char* out, size_t size) {
  for (const auto& line : split_lines(text)) {
    if (!starts_with(line, "PRETTY_NAME=")) continue;
    std::string value = line.substr(12);
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
      value = value.substr(1, value.size() - 2);
    }
    std::snprintf(out, size, "%s", value.c_str());
    return true;
  }
  return false;
}

void MonitorParser::apply(MonitorState* state, const CpuTimes& cpu, const NetCounters& net,
                          int64_t timestamp_ms, HostSample* sample) {
  sample->timestamp = timestamp_ms;
  if (state->primed) {
    const uint64_t total_delta = cpu.total() - state->cpu.total();
    const uint64_t busy_delta = cpu.busy() - state->cpu.busy();
    if (total_delta > 0) {
      sample->cpu_percent = 100.0 * static_cast<double>(busy_delta) / static_cast<double>(total_delta);
    }
    const double elapsed = static_cast<double>(timestamp_ms - state->timestamp_ms) / 1000.0;
    if (elapsed > 0.2) {
      const uint64_t rx_delta = net.rx_bytes >= state->net.rx_bytes
                                    ? net.rx_bytes - state->net.rx_bytes
                                    : 0;
      const uint64_t tx_delta = net.tx_bytes >= state->net.tx_bytes
                                    ? net.tx_bytes - state->net.tx_bytes
                                    : 0;
      sample->net_rx_kbps = static_cast<double>(rx_delta) / 1024.0 / elapsed;
      sample->net_tx_kbps = static_cast<double>(tx_delta) / 1024.0 / elapsed;
    }
  }
  sample->net_rx_bytes = net.rx_bytes;
  sample->net_tx_bytes = net.tx_bytes;
  state->cpu = cpu;
  state->net = net;
  state->timestamp_ms = timestamp_ms;
  state->primed = true;
}

}  // namespace fsc

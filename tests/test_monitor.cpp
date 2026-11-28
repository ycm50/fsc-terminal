#include <cstdio>
#include <string>

#include "core/monitor.h"

namespace {
int failures = 0;
void expect(bool condition, const char* message) {
  if (!condition) {
    std::printf("FAIL: %s\n", message);
    ++failures;
  }
}
}  // namespace

int main() {
  fsc::CpuTimes cpu;
  expect(fsc::MonitorParser::parse_cpu(
             "cpu  1234 56 789 10000 100 12 34 5 0 0\n"
             "cpu0 100 0 100 1000 0 0 0 0 0 0",
             &cpu),
         "parse /proc/stat");
  expect(cpu.user == 1234 && cpu.system == 789 && cpu.idle == 10000, "cpu fields");
  expect(cpu.total() == 1234 + 56 + 789 + 10000 + 100 + 12 + 34 + 5, "cpu total");

  uint64_t total = 0, available = 0, swap_total = 0, swap_free = 0;
  expect(fsc::MonitorParser::parse_meminfo(
             "MemTotal:       16384000 kB\n"
             "MemFree:         1000000 kB\n"
             "MemAvailable:    8000000 kB\n"
             "Buffers:          200000 kB\n"
             "Cached:          3000000 kB\n"
             "SwapTotal:       2097152 kB\n"
             "SwapFree:        1048576 kB\n",
             &total, &available, &swap_total, &swap_free),
         "parse meminfo");
  expect(total == 16384000ULL * 1024, "mem total bytes");
  expect(available == 8000000ULL * 1024, "mem available bytes");
  expect(swap_total == 2097152ULL * 1024, "swap total");

  fsc::NetCounters net;
  expect(fsc::MonitorParser::parse_netdev(
             "    lo: 100 0 0 0 0 0 0 0 200 0 0 0 0 0 0 0\n"
             "  eth0: 5000 10 0 0 0 0 0 0 3000 5 0 0 0 0 0 0\n"
             "  eth1: 1000 1 0 0 0 0 0 0 500 1 0 0 0 0 0 0\n",
             &net),
         "parse netdev");
  expect(net.rx_bytes == 6000, "net rx excludes loopback");
  expect(net.tx_bytes == 3500, "net tx excludes loopback");

  uint64_t disk_total = 0, disk_used = 0;
  expect(fsc::MonitorParser::parse_df(
             "Filesystem     1024-blocks      Used Available Capacity Mounted on\n"
             "/dev/sda1         20480000  10240000  10240000      50% /\n"
             "/dev/loop0          102400    102400         0     100% /snap/core\n",
             &disk_total, &disk_used),
         "parse df");
  expect(disk_total == 20480000ULL * 1024, "df total skips loop devices");
  expect(disk_used == 10240000ULL * 1024, "df used");

  // busybox style output (Alpine): overlay root, no /dev device.
  uint64_t busy_total = 0, busy_used = 0;
  expect(fsc::MonitorParser::parse_df(
             "Filesystem           1024-blocks    Used Available Capacity Mounted on\n"
             "overlayfs                1048576  524288    524288      50% /\n"
             "tmpfs                      65536       0     65536       0% /dev\n"
             "shm                        65536       0     65536       0% /dev/shm\n",
             &busy_total, &busy_used),
         "parse df (busybox)");
  expect(busy_total == 1048576ULL * 1024, "busybox df total");
  expect(busy_used == 524288ULL * 1024, "busybox df used");

  char uptime_text[40] = {};
  expect(fsc::MonitorParser::parse_uptime_text("93784.55 700000.11", uptime_text,
                                               sizeof(uptime_text)),
         "parse uptime");
  expect(std::string(uptime_text) == "1 天 2 小时 3 分", "uptime formatting");

  double load1 = 0, load5 = 0, load15 = 0;
  expect(fsc::MonitorParser::parse_loadavg("0.52 0.58 0.59 1/123 4567", &load1, &load5, &load15),
         "parse loadavg");
  expect(load1 > 0.5 && load1 < 0.53, "load1 value");

  char os_name[64] = {};
  expect(fsc::MonitorParser::parse_os_release_text(
             "NAME=\"Debian\"\nPRETTY_NAME=\"Debian GNU/Linux 12\"\n", os_name,
             sizeof(os_name)),
         "parse os-release");
  expect(std::string(os_name) == "Debian GNU/Linux 12", "os name unquoted");

  char ip[48] = {};
  expect(fsc::MonitorParser::parse_ip("10.0.0.5 172.17.0.1 fe80::1 ", ip, sizeof(ip)), "parse ip");
  expect(std::string(ip) == "10.0.0.5", "ip picks first global v4");

  fsc::DiskEntry disks[6];
  const int disk_count = fsc::MonitorParser::parse_disk_table(
      "/ 20480000 10240000\n/data 1024000 512000\ntmpfs 1024 512\n", disks, 6);
  expect(disk_count == 2, "disk table rows");
  expect(std::string(disks[0].mount) == "/", "disk mount");
  expect(disks[0].total == 20480000ULL * 1024, "disk total");
  expect(disks[1].available == 512000ULL * 1024, "disk available");

  fsc::ProcessEntry processes[5];
  const int process_count =
      fsc::MonitorParser::parse_processes("12.5 3.1 nginx\n8.0 1.2 dockerd\n", processes, 5);
  expect(process_count == 2, "process rows");
  expect(std::string(processes[0].command) == "nginx", "process command");
  expect(processes[0].cpu > 12.4 && processes[0].cpu < 12.6, "process cpu");

  // Rate computation.
  fsc::MonitorState state;
  fsc::HostSample sample;
  fsc::CpuTimes first;
  first.user = 100;
  first.idle = 900;
  fsc::NetCounters net_first;
  net_first.rx_bytes = 1000;
  net_first.tx_bytes = 1000;
  fsc::MonitorParser::apply(&state, first, net_first, 1000, &sample);
  expect(sample.cpu_percent == 0, "first sample has no rate");

  fsc::CpuTimes second;
  second.user = 150;
  second.idle = 950;
  fsc::NetCounters net_second;
  net_second.rx_bytes = 3048;
  net_second.tx_bytes = 1000;
  fsc::MonitorParser::apply(&state, second, net_second, 3000, &sample);
  expect(sample.cpu_percent > 49.0 && sample.cpu_percent < 51.0, "cpu percent between samples");
  // 2048 bytes over 2 s == 1 KiB/s
  expect(sample.net_rx_kbps > 0.99 && sample.net_rx_kbps < 1.01, "rx rate in KiB/s");

  if (failures == 0) {
    std::printf("test_monitor: all checks passed\n");
    return 0;
  }
  std::printf("test_monitor: %d failure(s)\n", failures);
  return 1;
}

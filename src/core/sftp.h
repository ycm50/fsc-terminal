// SFTP client built on an SshSession (its own session, separate from terminals).
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/ssh.h"

struct _LIBSSH2_SFTP;

namespace fsc {

struct RemoteEntry {
  std::string name;
  std::string path;
  bool is_dir = false;
  bool is_link = false;
  uint64_t size = 0;
  uint32_t mode = 0;
  int64_t mtime = 0;
  std::string permissions() const;  // "drwxr-xr-x"
};

class SftpClient {
 public:
  SftpClient();
  ~SftpClient();
  SftpClient(const SftpClient&) = delete;
  SftpClient& operator=(const SftpClient&) = delete;

  bool attach(std::shared_ptr<SshSession> session, std::string* error);
  // Closes the SFTP subsystem; safe to call before the session goes away.
  void detach();
  bool valid() const { return sftp_ != nullptr; }

  bool list(const std::string& path, std::vector<RemoteEntry>& entries, std::string* error);
  bool home(std::string* path, std::string* error);
  bool realpath(const std::string& path, std::string* resolved, std::string* error);

  bool mkdir(const std::string& path, std::string* error);
  bool remove(const std::string& path, bool recursive, std::string* error);
  bool rename(const std::string& from, const std::string& to, std::string* error);
  bool chmod(const std::string& path, int mode, std::string* error);

  using ProgressFn = std::function<bool(uint64_t done, uint64_t total)>;
  bool download(const std::string& remote, const std::string& local, const ProgressFn& progress,
                std::string* error);
  bool upload(const std::string& local, const std::string& remote, const ProgressFn& progress,
              std::string* error);
  // Recursive helpers used by the file panel.
  bool download_tree(const std::string& remote, const std::string& local,
                     const ProgressFn& progress, std::string* error, int depth = 0);
  bool upload_tree(const std::string& local, const std::string& remote,
                   const ProgressFn& progress, std::string* error, int depth = 0);
  bool read_file(const std::string& remote, std::string* content, size_t max_bytes,
                 std::string* error);

 private:
  std::shared_ptr<SshSession> session_;
  struct _LIBSSH2_SFTP* sftp_ = nullptr;
};

}  // namespace fsc

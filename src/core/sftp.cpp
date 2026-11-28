#include <mutex>
#include <vector>
#include <memory>
#include "core/sftp.h"

#include <cstdio>

#include <libssh2.h>
#include <libssh2_sftp.h>

#include "core/config.h"
#include "core/json.h"

namespace fsc {
namespace {

std::string sftp_error(SshSession* session, const std::string& action) {
  std::string text = action;
  if (!session || !session->raw_session()) return text;
  char* message = nullptr;
  int length = 0;
  libssh2_session_last_error(session->raw_session(), &message, &length, 0);
  if (message) text += std::string(": ") + std::string(message, static_cast<size_t>(length));
  return text;
}

std::string join_remote(const std::string& base, const std::string& name) {
  if (base.empty() || base == ".") return name;
  if (base.back() == '/') return base + name;
  return base + "/" + name;
}

}  // namespace

std::string RemoteEntry::permissions() const {
  std::string text(10, '-');
  if (is_dir) text[0] = 'd';
  else if (is_link) text[0] = 'l';
  const char* rwx = "rwxrwxrwx";
  for (int i = 0; i < 9; ++i) {
    if (mode & (1u << (8 - i))) text[static_cast<size_t>(i + 1)] = rwx[i];
  }
  return text;
}

SftpClient::SftpClient() = default;

SftpClient::~SftpClient() {
  if (!sftp_) return;
  // The session may already be gone; libssh2 must not be touched then.
  if (session_ && session_->raw_session()) {
    std::lock_guard<std::mutex> lock(session_->io_mutex());
    libssh2_sftp_shutdown(sftp_);
  }
  sftp_ = nullptr;
}

void SftpClient::detach() {
  if (sftp_ && session_ && session_->raw_session()) {
    std::lock_guard<std::mutex> lock(session_->io_mutex());
    libssh2_sftp_shutdown(sftp_);
  }
  sftp_ = nullptr;
  session_.reset();
}

bool SftpClient::attach(std::shared_ptr<SshSession> session, std::string* error) {
  if (!session || !session->raw_session()) {
    if (error) *error = "session is not connected";
    return false;
  }
  std::lock_guard<std::mutex> lock(session->io_mutex());
  libssh2_session_set_blocking(session->raw_session(), 1);
  sftp_ = libssh2_sftp_init(session->raw_session());
  if (!sftp_) {
    if (error) *error = sftp_error(session.get(), "sftp init failed");
    return false;
  }
  session_ = std::move(session);
  return true;
}

bool SftpClient::list(const std::string& path, std::vector<RemoteEntry>& entries,
                      std::string* error) {
  entries.clear();
  if (!sftp_ || !session_ || !session_->raw_session()) {
    if (error) *error = "sftp not initialised";
    return false;
  }
  std::lock_guard<std::mutex> lock(session_->io_mutex());
  LIBSSH2_SFTP_HANDLE* handle = libssh2_sftp_open_ex(
      sftp_, path.c_str(), static_cast<unsigned int>(path.size()), 0, 0,
      LIBSSH2_SFTP_OPENDIR);
  if (!handle) {
    if (error) *error = sftp_error(session_.get(), "cannot open directory " + path);
    return false;
  }
  char name[1024];
  LIBSSH2_SFTP_ATTRIBUTES attributes{};
  for (;;) {
    const int rc = libssh2_sftp_readdir_ex(handle, name, sizeof(name), nullptr, 0, &attributes);
    if (rc == 0) break;
    if (rc < 0) {
      if (error) *error = sftp_error(session_.get(), "readdir failed");
      libssh2_sftp_close_handle(handle);
      return false;
    }
    std::string entry_name(name, static_cast<size_t>(rc));
    if (entry_name == "." || entry_name == "..") continue;
    RemoteEntry entry;
    entry.name = entry_name;
    entry.path = join_remote(path, entry_name);
    entry.mode = attributes.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS ? attributes.permissions : 0;
    entry.size = attributes.flags & LIBSSH2_SFTP_ATTR_SIZE ? attributes.filesize : 0;
    entry.mtime = attributes.flags & LIBSSH2_SFTP_ATTR_ACMODTIME ? attributes.mtime : 0;
    entry.is_dir = LIBSSH2_SFTP_S_ISDIR(entry.mode);
    entry.is_link = LIBSSH2_SFTP_S_ISLNK(entry.mode);
    entries.push_back(entry);
  }
  libssh2_sftp_close_handle(handle);
  return true;
}

bool SftpClient::home(std::string* path, std::string* error) {
  if (!sftp_) {
    if (error) *error = "sftp not initialised";
    return false;
  }
  std::lock_guard<std::mutex> lock(session_->io_mutex());
  char buffer[1024] = {};
  const int rc = libssh2_sftp_realpath(sftp_, ".", buffer, sizeof(buffer) - 1);
  if (rc < 0) {
    if (error) *error = sftp_error(session_.get(), "cannot resolve home directory");
    *path = "/";
    return false;
  }
  buffer[rc] = '\0';
  *path = buffer;
  return true;
}

bool SftpClient::realpath(const std::string& path, std::string* resolved, std::string* error) {
  if (!sftp_) {
    if (error) *error = "sftp not initialised";
    return false;
  }
  std::lock_guard<std::mutex> lock(session_->io_mutex());
  char buffer[2048] = {};
  const int rc = libssh2_sftp_realpath(sftp_, path.c_str(), buffer, sizeof(buffer) - 1);
  if (rc < 0) {
    if (error) *error = sftp_error(session_.get(), "cannot resolve " + path);
    return false;
  }
  buffer[rc] = '\0';
  *resolved = buffer;
  return true;
}

bool SftpClient::mkdir(const std::string& path, std::string* error) {
  if (!sftp_) {
    if (error) *error = "sftp not initialised";
    return false;
  }
  std::lock_guard<std::mutex> lock(session_->io_mutex());
  if (libssh2_sftp_mkdir_ex(sftp_, path.c_str(), static_cast<unsigned int>(path.size()), 0755) != 0) {
    if (error) *error = sftp_error(session_.get(), "mkdir failed: " + path);
    return false;
  }
  return true;
}

bool SftpClient::remove(const std::string& path, bool recursive, std::string* error) {
  if (!sftp_) {
    if (error) *error = "sftp not initialised";
    return false;
  }
  std::vector<RemoteEntry> entries;
  std::string list_error;
  if (list(path, entries, &list_error)) {
    if (!recursive) {
      if (error) *error = "directory is not empty: " + path;
      return false;
    }
    for (const auto& entry : entries) {
      if (!remove(entry.path, true, error)) return false;
    }
    std::lock_guard<std::mutex> lock(session_->io_mutex());
    if (libssh2_sftp_rmdir_ex(sftp_, path.c_str(), static_cast<unsigned int>(path.size())) != 0) {
      if (error) *error = sftp_error(session_.get(), "rmdir failed: " + path);
      return false;
    }
    return true;
  }

  std::lock_guard<std::mutex> lock(session_->io_mutex());
  if (libssh2_sftp_unlink_ex(sftp_, path.c_str(), static_cast<unsigned int>(path.size())) != 0) {
    if (error) *error = sftp_error(session_.get(), "unlink failed: " + path);
    return false;
  }
  return true;
}

bool SftpClient::rename(const std::string& from, const std::string& to, std::string* error) {
  if (!sftp_) {
    if (error) *error = "sftp not initialised";
    return false;
  }
  std::lock_guard<std::mutex> lock(session_->io_mutex());
  if (libssh2_sftp_rename_ex(sftp_, from.c_str(), static_cast<unsigned int>(from.size()), to.c_str(),
                             static_cast<unsigned int>(to.size()),
                             LIBSSH2_SFTP_RENAME_OVERWRITE | LIBSSH2_SFTP_RENAME_ATOMIC) != 0) {
    if (error) *error = sftp_error(session_.get(), "rename failed");
    return false;
  }
  return true;
}

bool SftpClient::chmod(const std::string& path, int mode, std::string* error) {
  if (!sftp_) {
    if (error) *error = "sftp not initialised";
    return false;
  }
  std::lock_guard<std::mutex> lock(session_->io_mutex());
  LIBSSH2_SFTP_ATTRIBUTES attributes{};
  attributes.flags = LIBSSH2_SFTP_ATTR_PERMISSIONS;
  attributes.permissions = static_cast<unsigned long>(mode);
  if (libssh2_sftp_stat_ex(sftp_, path.c_str(), static_cast<unsigned int>(path.size()),
                           LIBSSH2_SFTP_SETSTAT, &attributes) != 0) {
    if (error) *error = sftp_error(session_.get(), "chmod failed");
    return false;
  }
  return true;
}

bool SftpClient::download(const std::string& remote, const std::string& local,
                          const ProgressFn& progress, std::string* error) {
  if (!sftp_) {
    if (error) *error = "sftp not initialised";
    return false;
  }
  std::lock_guard<std::mutex> lock(session_->io_mutex());
  LIBSSH2_SFTP_HANDLE* handle = libssh2_sftp_open_ex(
      sftp_, remote.c_str(), static_cast<unsigned int>(remote.size()), LIBSSH2_FXF_READ, 0,
      LIBSSH2_SFTP_OPENFILE);
  if (!handle) {
    if (error) *error = sftp_error(session_.get(), "cannot open remote file " + remote);
    return false;
  }
  LIBSSH2_SFTP_ATTRIBUTES attributes{};
  uint64_t total = 0;
  if (libssh2_sftp_fstat(handle, &attributes) == 0 && (attributes.flags & LIBSSH2_SFTP_ATTR_SIZE)) {
    total = attributes.filesize;
  }

  const std::wstring wide_local = wide_from_utf8(local);
  FILE* file = _wfopen(wide_local.c_str(), L"wb");
  if (!file) {
    if (error) *error = "cannot create local file " + local;
    libssh2_sftp_close_handle(handle);
    return false;
  }

  std::vector<char> buffer(256 * 1024);
  uint64_t done = 0;
  bool ok = true;
  for (;;) {
    const ssize_t bytes = libssh2_sftp_read(handle, buffer.data(), buffer.size());
    if (bytes == 0) break;
    if (bytes < 0) {
      if (error) *error = sftp_error(session_.get(), "read failed");
      ok = false;
      break;
    }
    if (fwrite(buffer.data(), 1, static_cast<size_t>(bytes), file) != static_cast<size_t>(bytes)) {
      if (error) *error = "local write failed";
      ok = false;
      break;
    }
    done += static_cast<uint64_t>(bytes);
    if (progress && !progress(done, total)) {
      if (error) *error = "cancelled";
      ok = false;
      break;
    }
  }
  fclose(file);
  libssh2_sftp_close_handle(handle);
  return ok;
}

bool SftpClient::upload(const std::string& local, const std::string& remote,
                        const ProgressFn& progress, std::string* error) {
  if (!sftp_) {
    if (error) *error = "sftp not initialised";
    return false;
  }
  const std::wstring wide_local = wide_from_utf8(local);
  FILE* file = _wfopen(wide_local.c_str(), L"rb");
  if (!file) {
    if (error) *error = "cannot open local file " + local;
    return false;
  }
  _fseeki64(file, 0, SEEK_END);
  const uint64_t total = static_cast<uint64_t>(_ftelli64(file));
  _fseeki64(file, 0, SEEK_SET);

  std::lock_guard<std::mutex> lock(session_->io_mutex());
  LIBSSH2_SFTP_HANDLE* handle = libssh2_sftp_open_ex(
      sftp_, remote.c_str(), static_cast<unsigned int>(remote.size()),
      LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_TRUNC,
      LIBSSH2_SFTP_S_IRUSR | LIBSSH2_SFTP_S_IWUSR | LIBSSH2_SFTP_S_IRGRP |
          LIBSSH2_SFTP_S_IROTH,
      LIBSSH2_SFTP_OPENFILE);
  if (!handle) {
    fclose(file);
    if (error) *error = sftp_error(session_.get(), "cannot create remote file " + remote);
    return false;
  }

  std::vector<char> buffer(128 * 1024);
  uint64_t done = 0;
  bool ok = true;
  for (;;) {
    const size_t bytes = fread(buffer.data(), 1, buffer.size(), file);
    if (bytes == 0) break;
    size_t offset = 0;
    while (offset < bytes) {
      const ssize_t written = libssh2_sftp_write(handle, buffer.data() + offset, bytes - offset);
      if (written < 0) {
        if (error) *error = sftp_error(session_.get(), "write failed");
        ok = false;
        break;
      }
      offset += static_cast<size_t>(written);
    }
    if (!ok) break;
    done += bytes;
    if (progress && !progress(done, total)) {
      if (error) *error = "cancelled";
      ok = false;
      break;
    }
  }
  fclose(file);
  libssh2_sftp_close_handle(handle);
  return ok;
}

bool SftpClient::download_tree(const std::string& remote, const std::string& local,
                               const ProgressFn& progress, std::string* error, int depth) {
  if (depth > 64) {
    if (error) *error = "directory nesting too deep";
    return false;
  }
  std::vector<RemoteEntry> entries;
  std::string list_error;
  if (!list(remote, entries, &list_error)) return download(remote, local, progress, error);

  ensure_directory(local);
  for (const auto& entry : entries) {
    const std::string target = local + "\\" + entry.name;
    if (entry.is_dir) {
      if (!download_tree(entry.path, target, progress, error, depth + 1)) return false;
    } else {
      if (!download(entry.path, target, progress, error)) return false;
    }
  }
  return true;
}

bool SftpClient::upload_tree(const std::string& local, const std::string& remote,
                             const ProgressFn& progress, std::string* error, int depth) {
  if (depth > 64) {
    if (error) *error = "directory nesting too deep";
    return false;
  }
  for (const auto& name : list_directory(local)) {
    const std::string source = local + "\\" + name;
    const std::string target = join_remote(remote, name);
    const DWORD attributes = GetFileAttributesW(wide_from_utf8(source).c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) continue;
    if (attributes & FILE_ATTRIBUTE_DIRECTORY) {
      std::string ignored;
      mkdir(target, &ignored);
      if (!upload_tree(source, target, progress, error, depth + 1)) return false;
    } else if (!upload(source, target, progress, error)) {
      return false;
    }
  }
  return true;
}

bool SftpClient::read_file(const std::string& remote, std::string* content, size_t max_bytes,
                           std::string* error) {
  if (!sftp_) {
    if (error) *error = "sftp not initialised";
    return false;
  }
  std::lock_guard<std::mutex> lock(session_->io_mutex());
  LIBSSH2_SFTP_HANDLE* handle = libssh2_sftp_open_ex(
      sftp_, remote.c_str(), static_cast<unsigned int>(remote.size()), LIBSSH2_FXF_READ, 0,
      LIBSSH2_SFTP_OPENFILE);
  if (!handle) {
    if (error) *error = sftp_error(session_.get(), "cannot open " + remote);
    return false;
  }
  content->clear();
  std::vector<char> buffer(64 * 1024);
  for (;;) {
    const ssize_t bytes = libssh2_sftp_read(handle, buffer.data(), buffer.size());
    if (bytes <= 0) break;
    content->append(buffer.data(), static_cast<size_t>(bytes));
    if (content->size() > max_bytes) break;
  }
  libssh2_sftp_close_handle(handle);
  return true;
}

}  // namespace fsc

// Parses an "ssh" command line into a Server entry.
//
// Supported (the subset people actually paste):
//   ssh root@1.2.3.4
//   ssh -p 2222 -l root 1.2.3.4
//   ssh -i C:\Users\me\.ssh\id_ed25519 root@host
//   ssh -o ProxyCommand="nc -X 5 -x 127.0.0.1:10808 %h %p" root@host
//   ssh -J jump@bastion root@target
//   ssh ssh://root@host:2222
//   ssh [::1]:2222 with -p
// Unknown flags are reported back as warnings instead of failing.
#pragma once

#include <string>
#include <vector>

#include "core/models.h"

namespace fsc {

struct SshCommandParse {
  Server server;
  std::vector<std::string> warnings;  // unsupported but harmless options
  std::string error;                  // set when parsing failed
  bool ok() const { return error.empty(); }
};

// Parses one command line. Leading "ssh"/"ssh.exe" and quoting are tolerated.
SshCommandParse parse_ssh_command(const std::string& command);

}  // namespace fsc

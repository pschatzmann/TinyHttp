#pragma once
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

// Asks the operating system for an unused port
inline int freePort() {
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t len = sizeof(addr);
  int result = 0;
  if (::bind(fd, (sockaddr*)&addr, sizeof(addr)) == 0 &&
      ::getsockname(fd, (sockaddr*)&addr, &len) == 0)
    result = ntohs(addr.sin_port);
  ::close(fd);
  return result;
}

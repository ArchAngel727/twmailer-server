#pragma once

#include <chrono>
#include <string>
#include <unistd.h>

struct Connection {
  int fd;
  std::string buffer;
  std::chrono::steady_clock::time_point last_active;

  explicit Connection(int fd)
      : fd(fd), last_active(std::chrono::steady_clock::now()) {}
  ~Connection() { close(fd); }

  Connection(const Connection &) = delete;
  Connection &operator=(const Connection &) = delete;
};

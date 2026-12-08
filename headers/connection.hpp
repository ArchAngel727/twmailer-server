#pragma once

#include "./session.hpp"
#include "./types.hpp"
#include <chrono>
#include <string>
#include <unistd.h>

struct Connection {
  i32 fd;
  std::string ip;
  std::string buffer;
  std::chrono::steady_clock::time_point last_active;
  std::optional<Session> session;

  explicit Connection(int fd, std::string ip)
      : fd(fd), ip(ip), last_active(std::chrono::steady_clock::now()) {}
  ~Connection() { close(fd); }

  Connection(const Connection &) = delete;
  Connection &operator=(const Connection &) = delete;
};

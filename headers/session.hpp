#pragma once

#include <chrono>

using Clock = std::chrono::system_clock;

struct Session {
  std::string username;
  Clock::time_point expires_at;
  std::optional<Clock::time_point> banned_at;
};

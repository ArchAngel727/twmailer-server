#pragma once

#include "./clock.hpp"
#include <chrono>

struct Session {
  std::string username;
  Clock::time_point expires_at;
};

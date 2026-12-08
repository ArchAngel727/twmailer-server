#pragma once

#include "./clock.hpp"
#include "types.hpp"

struct Ip {
  i64 failed_login_attempts = 0;
  std::optional<Clock::time_point> banned_at;
};

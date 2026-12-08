#pragma once

#include "ip.hpp"
#include "types.hpp"
#include <expected>
#include <optional>
#include <sqlite3.h>
#include <string>

namespace Ips {
std::expected<std::optional<Ip>, std::string>
get_login_attempts(sqlite3 *db, const std::string &ip);

std::expected<void, std::string>
update_login_attempts(sqlite3 *db, const std::string &ip, i64 failed_attempts);

std::expected<void, std::string> ban_ip(sqlite3 *db, const std::string &ip,
                                        Clock::time_point banned_at);
} // namespace Ips

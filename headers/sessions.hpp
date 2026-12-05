#pragma once

#include "session.hpp"
#include <expected>
#include <sqlite3.h>

using Stmt = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

namespace Sessions {
std::expected<std::optional<Session>, std::string>
load(sqlite3 *db, const std::string &username);

std::expected<void, std::string> save(sqlite3 *db, const Session &s);
} // namespace Sessions

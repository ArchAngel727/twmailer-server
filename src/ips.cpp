#include "../headers/ips.hpp"
#include "../headers/sqlite_helpers.hpp"
#include <expected>
#include <optional>
#include <sqlite3.h>

namespace Ips {
std::expected<void, std::string>
update_login_attempts(sqlite3 *db, const std::string &ip, i64 failed_attempts) {
  sqlite3_stmt *raw = nullptr;

  // NOTE: `excluded.failed_attempts` is the values insertend into the `?`
  constexpr const char sql[] = "INSERT INTO ips (ip, failed_attempts) "
                               "VALUES (?, ?) "
                               "ON CONFLICT(ip) DO UPDATE SET "
                               "failed_attempts = excluded.failed_attempts;";

  if (sqlite3_prepare_v2(db, sql, -1, &raw, nullptr) != SQLITE_OK) {
    return std::unexpected(sqlite3_errmsg(db));
  }

  Stmt stmt(raw, sqlite3_finalize);

  sqlite3_bind_text(stmt.get(), 1, ip.c_str(), -1, SQLITE_TRANSIENT);

  sqlite3_bind_int64(stmt.get(), 2, failed_attempts);

  if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
    return std::unexpected(sqlite3_errmsg(db));
  }

  return {};
}

std::expected<std::optional<Ip>, std::string>
get_login_attempts(sqlite3 *db, const std::string &ip) {
  sqlite3_stmt *raw = nullptr;

  constexpr const char sql[] =
      "SELECT failed_attempts, banned_at FROM ips WHERE ip = ?;";

  if (sqlite3_prepare_v2(db, sql, -1, &raw, nullptr) != SQLITE_OK) {
    return std::unexpected(sqlite3_errmsg(db));
  }

  Stmt stmt(raw, sqlite3_finalize);

  sqlite3_bind_text(stmt.get(), 1, ip.c_str(), -1, SQLITE_TRANSIENT);

  i32 rc = sqlite3_step(stmt.get());

  if (rc == SQLITE_DONE) {
    return std::nullopt;
  }

  if (rc != SQLITE_ROW) {
    return std::unexpected(sqlite3_errmsg(db));
  }

  Ip db_ip{};
  db_ip.failed_login_attempts = sqlite3_column_int64(stmt.get(), 0);

  if (sqlite3_column_type(stmt.get(), 1) != SQLITE_NULL) {
    db_ip.banned_at =
        SqliteHelpers::time_from_db(sqlite3_column_int64(stmt.get(), 1));
  }

  return db_ip;
}

std::expected<void, std::string> ban_ip(sqlite3 *db, const std::string &ip,
                                        Clock::time_point banned_at) {
  sqlite3_stmt *raw = nullptr;

  constexpr const char sql[] = "UPDATE ips "
                               "SET banned_at = ? "
                               "WHERE ip = ?;";

  if (sqlite3_prepare_v2(db, sql, -1, &raw, nullptr) != SQLITE_OK) {
    return std::unexpected(sqlite3_errmsg(db));
  }

  Stmt stmt(raw, sqlite3_finalize);

  sqlite3_bind_int64(stmt.get(), 1, SqliteHelpers::to_db_time(banned_at));

  sqlite3_bind_text(stmt.get(), 2, ip.c_str(), -1, SQLITE_TRANSIENT);

  if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
    return std::unexpected(sqlite3_errmsg(db));
  }

  return {};
}
} // namespace Ips

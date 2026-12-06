#include "../headers/sessions.hpp"
#include "../headers/session.hpp"
#include "../headers/sessions.hpp"
#include "../headers/types.hpp"
#include <expected>
#include <sqlite3.h>

namespace {
sqlite3_int64 to_db_time(Clock::time_point tp) {
  return std::chrono::duration_cast<std::chrono::seconds>(tp.time_since_epoch())
      .count();
}

Clock::time_point time_from_db(sqlite3_int64 secs) {
  return Clock::time_point{std::chrono::seconds{secs}};
}
} // namespace

namespace Sessions {
std::expected<std::optional<Session>, std::string>
load(sqlite3 *db, const std::string &username) {
  sqlite3_stmt *raw = nullptr;

  char sql[] = "SELECT expires_at, banned_at FROM sessions WHERE username = ?";

  if (sqlite3_prepare_v2(db, sql, -1, &raw, nullptr) != SQLITE_OK) {
    return std::unexpected(sqlite3_errmsg(db));
  }

  Stmt stmt(raw, sqlite3_finalize);

  sqlite3_bind_text(stmt.get(), 1, username.c_str(), -1, SQLITE_TRANSIENT);

  i32 rc = sqlite3_step(stmt.get());

  if (rc == SQLITE_DONE) {
    return std::optional<Session>{};
  }

  if (rc != SQLITE_ROW) {
    return std::unexpected(sqlite3_errmsg(db));
  }

  Session s;
  s.username = username;
  s.expires_at = time_from_db(sqlite3_column_int64(stmt.get(), 0));

  if (sqlite3_column_type(stmt.get(), 1) != SQLITE_NULL) {
    s.banned_at = time_from_db(sqlite3_column_int64(stmt.get(), 1));
  }

  return s;
}

std::expected<void, std::string> save(sqlite3 *db, const Session &s) {
  sqlite3_stmt *raw = nullptr;

  char sql[] =
      "INSERT INTO sessions (username, expires_at, banned_at) "
      "VALUES (?, ?, ?) "
      "ON CONFLICT(username) DO UPDATE SET "
      "expires_at = excluded.expires_at, banned_at = excluded.banned_at";

  if (sqlite3_prepare_v2(db, sql, -1, &raw, nullptr) != SQLITE_OK) {
    return std::unexpected(sqlite3_errmsg(db));
  }

  Stmt stmt(raw, sqlite3_finalize);

  sqlite3_bind_text(stmt.get(), 1, s.username.c_str(), -1, SQLITE_TRANSIENT);

  sqlite3_bind_int64(stmt.get(), 2, to_db_time(s.expires_at));

  if (s.banned_at) {
    sqlite3_bind_int64(stmt.get(), 3, to_db_time(*s.banned_at));
  } else {
    sqlite3_bind_null(stmt.get(), 3);
  }

  if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
    return std::unexpected(sqlite3_errmsg(db));
  }

  return {};
}
} // namespace Sessions

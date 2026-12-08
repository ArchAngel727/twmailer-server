#include "../headers/sqlite_helpers.hpp"
#include "../headers/app.hpp"
#include "../headers/sqlite_db.hpp"
#include <chrono>
#include <iostream>
#include <sqlite3.h>

namespace SqliteHelpers {
sqlite3_int64 to_db_time(Clock::time_point tp) {
  return std::chrono::duration_cast<std::chrono::seconds>(tp.time_since_epoch())
      .count();
}

Clock::time_point time_from_db(sqlite3_int64 secs) {
  return Clock::time_point{std::chrono::seconds{secs}};
}

bool clean_db(App &app) {
  SqliteDb database(app.db_path);
  auto db = database.db;
  sqlite3_stmt *raw = nullptr;

  if (!db) {
    std::println(std::cerr, "no db");
    return false;
  }

  constexpr const char sql[] = "DELETE FROM Ips "
                               "WHERE failed_attempts = 0 "
                               "AND (banned_at IS NULL OR banned_at < ?);";

  if (sqlite3_prepare_v2(db, sql, -1, &raw, nullptr) != SQLITE_OK) {
    std::println(std::cerr, "{}", sqlite3_errmsg(db));
    return false;
  }

  Stmt stmt(raw, sqlite3_finalize);

  sqlite3_bind_int64(
      stmt.get(), 1,
      SqliteHelpers::to_db_time(Clock::now() - std::chrono::minutes(1)));

  if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
    std::println(std::cerr, "{}", sqlite3_errmsg(db));
    return false;
  }

  return true;
}
} // namespace SqliteHelpers

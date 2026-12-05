#include "../headers/sqlite_db.hpp"
#include <print>
#include <sqlite3.h>

sqlite3 *db = nullptr;

SqliteDb::SqliteDb(const std::string &path) {
  if (sqlite3_open(path.c_str(), &db) != SQLITE_OK) {
    std::println(stderr, "sqlite open: {}", sqlite3_errmsg(db));
    sqlite3_close(db);
    db = nullptr;
    return;
  }

  sqlite3_exec(db, "PRAGMA journal_mode=WAL", nullptr, nullptr, nullptr);
  sqlite3_busy_timeout(db, 5000);

  sqlite3_exec(db,
               "CREATE TABLE IF NOT EXISTS Sessions"
               "  username TEXT PRIMARY KEY,"
               "  expires_at INTEGER NOT NULL,"
               "  banned_at INTEGER"
               ");",
               nullptr, nullptr, nullptr);
}

SqliteDb::~SqliteDb() {
  if (db) {
    sqlite3_close(db);
  }
}

SqliteDb &thread_db(const std::string &path) {
  thread_local SqliteDb instance(path);
  return instance;
}

#include "../headers/sqlite_db.hpp"
#include <iostream>
#include <print>
#include <sqlite3.h>

sqlite3 *db = nullptr;

SqliteDb::SqliteDb(const std::string &path) {
  if (sqlite3_open(path.c_str(), &db) != SQLITE_OK) {
    std::println(std::cerr, "sqlite open: {}", sqlite3_errmsg(db));
    sqlite3_close(db);
    db = nullptr;
    return;
  }

  // NOTE: WAL (write ahead log) allows reads and writes to be performed from
  // different threads
  sqlite3_exec(db, "PRAGMA journal_mode=WAL", nullptr, nullptr, nullptr);
  sqlite3_busy_timeout(db, 5000);

  constexpr const char *tables[] = {
      "CREATE TABLE IF NOT EXISTS Sessions("
      "  username TEXT PRIMARY KEY,"
      "  expires_at INTEGER NOT NULL"
      ");",

      "CREATE TABLE IF NOT EXISTS Ips("
      "  ip TEXT PRIMARY KEY,"
      "  failed_attempts INTEGER NOT NULL DEFAULT 0,"
      "  banned_at INTEGER"
      ");"};

  // NOTE: Init db tables if they dont exist
  for (const char *sql : tables) {
    char *err = nullptr;

    if (sqlite3_exec(db, sql, nullptr, nullptr, &err) != SQLITE_OK) {
      std::println(std::cerr, "sql create table: {}", err);
      sqlite3_free(err);
      sqlite3_close(db);
      db = nullptr;
      return;
    }
  }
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

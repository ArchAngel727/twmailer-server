#pragma once

#include <sqlite3.h>
#include <string>

struct SqliteDb {
  sqlite3 *db = nullptr;

  explicit SqliteDb(const std::string &);
  ~SqliteDb();

  SqliteDb(const SqliteDb &) = delete;
  SqliteDb &operator=(const SqliteDb &) = delete;
};

SqliteDb &thread_db(const std::string &);

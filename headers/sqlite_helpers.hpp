#pragma once

#include "../headers/app.hpp"
#include "../headers/clock.hpp"
#include <sqlite3.h>

// NOTE: Unique pointer that holds a sql statement and a pointer that frees it
// once it goes out of scope
using Stmt = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

namespace SqliteHelpers {
sqlite3_int64 to_db_time(Clock::time_point tp);
Clock::time_point time_from_db(sqlite3_int64 secs);
bool clean_db(App &app);
} // namespace SqliteHelpers

#pragma once

#include "types.hpp"
#include <filesystem>
#include <string>

namespace fs = std::filesystem;

struct App {
  u16 port;
  fs::path dir;
  std::string buffer;
  std::string db_path;
};

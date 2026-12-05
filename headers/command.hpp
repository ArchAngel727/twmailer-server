#pragma once

#include <functional>
#include <string>

struct Command {
  std::string command;
  std::move_only_function<void(int)> callback;
};

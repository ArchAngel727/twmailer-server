#pragma once

#include "../headers/app.hpp"
#include "../headers/connection.hpp"
#include <functional>
#include <string>
#include <unordered_map>

using Command = std::move_only_function<bool(Connection &, const App &) const>;

struct CmdManager {
private:
  std::unordered_map<std::string, Command> cmds;

public:
  void register_command(std::string, Command);
  const Command *get_callback(std::string cmd) const;
};

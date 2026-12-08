#pragma once

#include "types.hpp"
#include <optional>
#include <string>
#include <vector>

std::vector<std::string> split_string(const std::string &);
void trim_string(std::string &);

i32 send_str(i32 fd, const std::string &str);
std::optional<std::string> recv_line(i32 fd, std::string &buffer);

std::optional<i32> parse_int(std::string_view str);

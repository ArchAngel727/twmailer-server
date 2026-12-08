#include "../headers/helper_fn.hpp"
#include "../headers/globals.hpp"
#include <sstream>
#include <sys/socket.h>

std::vector<std::string> split_string(const std::string &str) {
  std::vector<std::string> out;
  std::istringstream iss(str);
  std::string line;

  while (std::getline(iss, line)) {
    out.push_back(std::move(line));
  }

  return out;
}

void trim_string(std::string &str) {
  constexpr const char *to_remove = " \n\t\r";
  str.erase(str.find_last_not_of(to_remove) + 1);
  str.erase(0, str.find_first_not_of(to_remove));
}

// NOTE: Loop over buffer ( string ) until the whole thing has been sent
i32 send_str(i32 fd, const std::string &str) {
  std::string out = str;

  // NOTE: Spec doc requires '\n' as line terminator
  if (str.empty() || str.back() != '\n') {
    out.push_back('\n');
  }

  const char *p = out.data();
  size_t left = out.size();

  // NOTE: Loop because sometimes send() does not send everything
  while (left > 0) {
    ssize_t n = send(fd, p, left, MSG_NOSIGNAL);

    if (n == -1) {
      std::perror("Failed to send str to server");
      return EXIT_FAILURE;
    }

    p += n;
    left -= static_cast<size_t>(n);
  }

  return EXIT_SUCCESS;
}

// NOTE: Read from socket buffer until a line terminator is reached
std::optional<std::string> recv_line(i32 fd, std::string &buffer) {
  while (true) {
    size_t pos = buffer.find('\n');

    if (pos != std::string::npos) {
      std::string line = buffer.substr(0, pos);
      buffer.erase(0, pos + 1);

      if (!line.empty() && line.back() == '\r') {
        line.pop_back();
      }

      return line;
    }

    char buf[4096];
    ssize_t n = recv(fd, buf, sizeof(buf), 0);

    if (n == 0) {
      return std::nullopt;
    }

    if (n == -1) {
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
        if (is_running) {
          continue;
        }

        return std::nullopt;
      }

      if (errno != EINTR) {
        std::perror("recv");
        return std::nullopt;
      }
    }

    buffer.append(buf, static_cast<size_t>(n));
  }
}

// NOTE: Parse a string into an i32 (size32_t)
std::optional<i32> parse_int(std::string_view str) {
  i32 value = 0;

  auto [ptr, ec] = std::from_chars(str.data(), str.data() + str.size(), value);

  // NOTE: Check if parse was sucessful
  if (ec != std::errc{}) {
    return std::nullopt;
  }

  // NOTE: Check if the whole string was consumed
  if (ptr != str.data() + str.size()) {
    return std::nullopt;
  }

  return value;
}

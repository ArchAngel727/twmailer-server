#include "../headers/cmd_manager.hpp"
#include "../headers/data_manager.hpp"
#include "../headers/helper_fn.hpp"
#include "../headers/ips.hpp"
#include "../headers/ldap_handle.hpp"
#include "../headers/sessions.hpp"
#include "../headers/sqlite_db.hpp"
#include "../headers/sqlite_helpers.hpp"
#include "../headers/thread_pool.hpp"
#include <arpa/inet.h>
#include <asm-generic/socket.h>
#include <bits/types/sigset_t.h>
#include <bits/types/struct_timeval.h>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <getopt.h>
#include <iostream>
#include <lber.h>
#include <ldap.h>
#include <memory>
#include <netinet/in.h>
#include <optional>
#include <print>
#include <ranges>
#include <signal.h>
#include <sqlite3.h>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <sys/types.h>
#include <system_error>
#include <thread>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

std::atomic<bool> is_running{true};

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

std::optional<App> read_args(i32 argc, char *argv[]) {
  // NOTE: Return if not enough args
  if (argc < 3) {
    return std::nullopt;
  }

  u16 port = 0;
  fs::path path;
  std::string buffer;
  buffer.reserve(4096);

  // NOTE: Parse port
  auto parsed_int = parse_int(argv[1]);

  if (!parsed_int) {
    std::println(std::cerr, "Invalid port: {}", argv[1]);
    return std::nullopt;
  }

  if (*parsed_int > 65535) {
    std::println(std::cerr, "Invalid port range: {}", *parsed_int);
    return std::nullopt;
  }

  port = static_cast<u16>(*parsed_int);

  // NOTE: Get cwd
  std::error_code ec;
  path = fs::absolute(argv[2], ec).lexically_normal();

  if (ec) {
    std::println(std::cerr, "Could not get cwd: {}", ec.message());
    return std::nullopt;
  }

  // NOTE: Create new app instance
  return App{
      .port = port, .dir = path, .buffer = buffer, .db_path = "./database.db"};
}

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

void register_cmds(CmdManager &cmd_manager) {
  cmd_manager.register_command(
      std::string("send"), [](Connection &conn, const App &app) {
        std::vector<std::string> lines;

        // NOTE: Check if user have a valid session
        if (!conn.session) {
          send_str(conn.fd, "ERR");
          return true;
        }

        while (auto str = recv_line(conn.fd, conn.buffer)) {
          if (!str->empty()) {
            if (*str == ".") {
              break;
            }

            trim_string(*str);
            lines.push_back(std::move(*str));
          }
        }

        std::string message = lines | std::views::drop(3) |
                              std::views::join_with('\n') |
                              std::ranges::to<std::string>();

        Mail mail{
            .from = conn.session->username,
            .to = std::move(lines[0]),
            .subject = std::move(lines[1]),
            .message = std::move(message),
        };

        // NOTE: Write email to spool directory
        if (!DataManager::write_mail(app.dir, mail)) {
          send_str(conn.fd, "ERR");
          return true;
        }

        send_str(conn.fd, "OK");

        return true;
      });

  cmd_manager.register_command(
      std::string("list"), [](Connection &conn, const App &app) {
        std::string user, response_msg = "ERR";

        // NOTE: Check if user have a valid session
        if (conn.session) {
          user = conn.session->username;
        } else {
          send_str(conn.fd, "ERR");
          return true;
        }

        auto mails = DataManager::list_mail_for_user(app.dir, user);

        if (!mails) {
          send_str(conn.fd, response_msg);
          return true;
        }

        response_msg = std::format("{}\n", mails->size());

        for (auto [i, mail] : std::views::enumerate(*mails)) {
          response_msg += std::format("{}: {}", i + 1, mail);
        }

        send_str(conn.fd, response_msg);

        return true;
      });

  cmd_manager.register_command(std::string("read"), [](Connection &conn,
                                                       const App &app) {
    size_t msg_number;
    std::string user;
    std::vector<std::string> lines;

    // NOTE: Check if user have a valid session
    if (conn.session) {
      user = conn.session->username;
    } else {
      send_str(conn.fd, "ERR");
      return true;
    }

    while (auto line = recv_line(conn.fd, conn.buffer)) {
      if (!line->empty()) {
        lines.push_back(std::move(*line));

        if (lines.size() >= 1) {
          break;
        }
      }
    }

    auto parsed_int = parse_int(lines.at(0));

    if (!parsed_int) {
      std::println(std::cerr, "Could not parse int");
      send_str(conn.fd, "ERR");
      return true;
    }

    msg_number = static_cast<u32>(*parsed_int);

    auto mails = DataManager::list_mail_for_user(app.dir, user);

    // NOTE: Check if email's were obtained
    if (!mails) {
      std::println(std::cerr, "Could not get mails");
      send_str(conn.fd, "ERR");
      return true;
    }

    // NOTE: Check if user input is valid
    if (msg_number == 0 || msg_number > mails->size()) {
      std::println(std::cerr, "Invalid index: {}", msg_number);
      send_str(conn.fd, "ERR");
      return true;
    }

    // NOTE: Get email user selected
    std::string mail_name = (*mails)[msg_number - 1];
    auto mail = DataManager::get_mail_unserialized(app.dir, user, mail_name);

    // NOTE: Check if email was obtained
    if (!mail) {
      std::println(std::cerr, "Invalid mail");
      send_str(conn.fd, "ERR");
      return true;
    }

    send_str(conn.fd, *mail);

    return true;
  });

  cmd_manager.register_command(
      std::string("del"), [](Connection &conn, const App &app) {
        size_t msg_number;
        std::string user, response_msg = "ERR";
        std::vector<std::string> lines;

        // NOTE: Check if user have a valid session
        if (conn.session) {
          user = conn.session->username;
        } else {
          send_str(conn.fd, "ERR");
          return true;
        }

        while (auto line = recv_line(conn.fd, conn.buffer)) {
          if (!line->empty()) {
            lines.push_back(std::move(*line));

            if (lines.size() >= 1) {
              break;
            }
          }
        }

        auto parsed_int = parse_int(lines.at(1));

        if (!parsed_int) {
          send_str(conn.fd, "Err");
          return true;
        }

        msg_number = static_cast<u32>(*parsed_int);

        auto mails = DataManager::list_mail_for_user(app.dir, user);

        if (!mails) {
          std::println(std::cerr, "Could not get mails");
          send_str(conn.fd, response_msg);
          return true;
        }

        if (msg_number == 0 || msg_number > mails->size()) {
          std::println(std::cerr, "Invalid index: {}", msg_number);
          send_str(conn.fd, response_msg);
          return true;
        }

        std::string mail_name = (*mails)[msg_number - 1];

        if (!DataManager::delete_mail(app.dir, user, mail_name)) {
          send_str(conn.fd, response_msg);
          std::println(std::cerr, "Failed to delete mail {} for user {}",
                       mail_name, user);
          return true;
        }

        send_str(conn.fd, "OK");

        return true;
      });

  cmd_manager.register_command(std::string("quit"),
                               [](Connection &, const App &) { return false; });

  cmd_manager.register_command(
      std::string("login"), [](Connection &conn, const App &app) {
        std::vector<std::string> lines;

        while (auto line = recv_line(conn.fd, conn.buffer)) {
          if (line->empty()) {
            continue;
          }

          lines.push_back(std::move(*line));

          if (lines.size() >= 2) {
            break;
          }
        }

        auto username = std::move(lines[0]);
        auto password = std::move(lines[1]);
        auto db = thread_db(app.db_path).db;

        // NOTE: Get ip from db to check login count and banned status
        auto ip_result = Ips::get_login_attempts(db, conn.ip);

        // NOTE:
        // ip_result - Use to check if database worked
        // *ip_result - Use to check if ip was obtained from database
        // **ip_result - ip struct instance

        // NOTE: Check if response was error
        if (!ip_result) {
          std::println(std::cerr, "ip: {}", ip_result.error());
          send_str(conn.fd, "ERR");
          return true;
        }

        // NOTE: Check if ip was found in db
        if (*ip_result) {
          const Ip &ip = **ip_result;

          // NOTE: Check if user is banned
          if (ip.banned_at &&
              Clock::now() < *ip.banned_at + std::chrono::minutes(1)) {
            send_str(conn.fd, "ERR");
            return true;
          }
        }

        // NOTE: Credentails invalid
        if (!check_credentials(username, password)) {
          // NOTE: If ip does not exist in db, create new one
          Ip ip = ip_result->value_or(Ip{});

          ip.failed_login_attempts += 1;

          // NOTE: 3 or more failed login attempts
          if (ip.failed_login_attempts >= 3) {
            auto ban = Ips::ban_ip(db, conn.ip, Clock::now());

            if (!ban) {
              std::println(std::cerr, "ip ban: {}", ban.error());
              send_str(conn.fd, "ERR");
              return true;
            }

            ip.banned_at = Clock::now();
            ip.failed_login_attempts = 0;
          }

          auto saved =
              Ips::update_login_attempts(db, conn.ip, ip.failed_login_attempts);

          if (!saved) {
            std::println(std::cerr, "ip save: {}", saved.error());
            send_str(conn.fd, "ERR");
            return true;
          }

          send_str(conn.fd, "ERR");
          return true;
        }

        // NOTE: Reset login attempts on sucessful login
        auto saved = Ips::update_login_attempts(db, conn.ip, 0);

        if (!saved) {
          std::println(std::cerr, "ip save: {}", saved.error());
          send_str(conn.fd, "ERR");
          return true;
        }

        Session s{
            .username = std::move(username),
            .expires_at = Clock::now() + std::chrono::minutes(30),
        };

        // NOTE: Write session to db
        saved = Sessions::save(db, s);

        if (!saved) {
          std::println(std::cerr, "session save: {}", saved.error());
          send_str(conn.fd, "ERR");
          return true;
        }

        conn.session = std::move(s);

        send_str(conn.fd, "OK");

        return true;
      });
}

void signal_callback(i32 sig) {
  if (sig == SIGINT || sig == SIGTERM) {
    is_running = false;
  }
}

void init_sig_handler() {
  struct sigaction sa{};
  sa.sa_handler = signal_callback;
  sigemptyset(&sa.sa_mask);
  sa.sa_flags = 0;

  sigaction(SIGINT, &sa, nullptr);
  sigaction(SIGTERM, &sa, nullptr);
}

i32 init_server(App &app) {
  // NOTE: Opening socket
  int server_socket_fd = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in addr;

  // NOTE: Data for registering socket with the kernel
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_port = htons(app.port);
  addr.sin_addr.s_addr = htonl(INADDR_ANY);

  // NOTE: Setting socket options
  int opt = 1;
  if (setsockopt(server_socket_fd, SOL_SOCKET, SO_REUSEADDR, &opt,
                 sizeof(opt)) == -1) {
    std::perror("setsockopt");
    close(server_socket_fd);
    return EXIT_FAILURE;
  }

  // NOTE: Bind socket to address and port
  if (bind(server_socket_fd, (struct sockaddr *)&addr, sizeof(addr)) == -1 ||
      listen(server_socket_fd, 4) == -1) {
    std::perror("bind/listen error");
    close(server_socket_fd);
    return EXIT_FAILURE;
  }

  return server_socket_fd;
}

void handle_connection(Connection &conn, const CmdManager &cmd_manager,
                       const App &app) {
  while (auto line = recv_line(conn.fd, conn.buffer)) {
    // NOTE: Get pointer to callback fn for given command
    auto callback_ptr = cmd_manager.get_callback(*line);

    // NOTE: Check if ptr is valid
    if (callback_ptr == nullptr) {
      std::println(std::cerr, "Invalid function pointer for: {}", line.value());
      send_str(conn.fd, "ERR");
      continue;
    }

    // NOTE: Execute callback fn
    if (!(*callback_ptr)(conn, app)) {
      break;
    }
  }
}

bool check_db(App &app) {
  SqliteDb test(app.db_path);

  if (!test.db) {
    std::println(std::cerr, "invalid db");
    return false;
  }

  return true;
}

int main(int argc, char *argv[]) {
  i32 exit_code = EXIT_SUCCESS;

  std::println("Starting server...");

  // NOTE: Initialise SIG_INT and SIG_TERM handler
  init_sig_handler();

  auto app = read_args(argc, argv);

  // NOTE: Checking args and constructing app
  if (!app.has_value()) {
    std::println(std::cerr, "failed to setup app struct");
    return EXIT_FAILURE;
  }

  if (!check_db(*app)) { // NOTE: Checking if the db is valid
    return EXIT_FAILURE;
  } else if (!SqliteHelpers::clean_db(*app)) { // NOTE: Trim table
    std::println(std::cerr, "Failed to clean db");
  }

  CmdManager cmd_manager;

  // NOTE: Register callback lambdas for each command
  register_cmds(cmd_manager);

  // NOTE: Register signals for threads too
  sigset_t sigs;
  sigemptyset(&sigs);
  sigaddset(&sigs, SIGINT);
  sigaddset(&sigs, SIGTERM);

  pthread_sigmask(SIG_BLOCK, &sigs, nullptr);
  ThreadPool pool(12);
  pthread_sigmask(SIG_UNBLOCK, &sigs, nullptr);

  // NOTE: Initialise server and get file descriptor
  int server_socket_fd = init_server(*app);

  std::println("Server started");

  // NOTE: This loop is where client connections spawn
  while (is_running) {
    sockaddr_storage address{};
    socklen_t address_len = sizeof(address);

    // NOTE: Accept client connection
    int client_fd = accept(
        server_socket_fd, reinterpret_cast<sockaddr *>(&address), &address_len);

    // NOTE: Set client socket timeout to 1 second
    timeval tv{1, 0};
    setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    if (client_fd == -1) {
      if (!is_running) {
        break;
      }

      switch (errno) {
      case EINTR:
      case ECONNABORTED:
      case EPROTO:
      case ENETDOWN:
      case ENETUNREACH:
      case EHOSTUNREACH:
        continue;

      case EMFILE:
      case ENFILE:
      case ENOBUFS:
      case ENOMEM:
        std::perror("retrying accept");
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        continue;
      }

      std::perror("accept");
      exit_code = EXIT_FAILURE;
      break;
    }

    char ip[INET6_ADDRSTRLEN] = {};

    // NOTE: Extract the ip of the connecting client
    if (address.ss_family == AF_INET) {
      sockaddr_in *ipv4 = reinterpret_cast<sockaddr_in *>(&address);
      inet_ntop(AF_INET, &ipv4->sin_addr, ip, sizeof(ip));
    } else if (address.ss_family == AF_INET6) {
      sockaddr_in6 *ipv6 = reinterpret_cast<sockaddr_in6 *>(&address);
      inet_ntop(AF_INET6, &ipv6->sin6_addr, ip, sizeof(ip));
    }

    auto conn = std::make_unique<Connection>(client_fd, std::move(ip));

    pool.submit([conn = std::move(conn), &cmd_manager, &app = *app]() mutable {
      handle_connection(*conn, cmd_manager, app);
    });
  }

  // NOTE: Closing server socket
  close(server_socket_fd);

  return exit_code;
}

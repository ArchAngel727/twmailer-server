#include "../headers/cmd_manager.hpp"
#include "../headers/commands.hpp"
#include "../headers/globals.hpp"
#include "../headers/helper_fn.hpp"
#include "../headers/sqlite_db.hpp"
#include "../headers/sqlite_helpers.hpp"
#include "../headers/thread_pool.hpp"
#include <arpa/inet.h>
#include <asm-generic/socket.h>
#include <bits/types/sigset_t.h>
#include <bits/types/struct_timeval.h>
#include <cerrno>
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
#include <signal.h>
#include <sqlite3.h>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <sys/types.h>
#include <system_error>
#include <thread>
#include <unistd.h>

namespace fs = std::filesystem;

std::atomic<bool> is_running{true};

// NOTE: Read program arguments and try to create global context (App)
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

// NOTE: callback fn for <C-c>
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

// NOTE: Loop while client is connected and listen for incoming data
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

// NOTE: Check if db exists or if not try to create it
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

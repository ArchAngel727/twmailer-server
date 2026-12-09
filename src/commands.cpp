#include "../headers/commands.hpp"
#include "../headers/cmd_manager.hpp"
#include "../headers/data_manager.hpp"
#include "../headers/helper_fn.hpp"
#include "../headers/ips.hpp"
#include "../headers/ldap_handle.hpp"
#include "../headers/sessions.hpp"
#include "../headers/sqlite_db.hpp"
#include <iostream>
#include <ranges>

namespace {
bool cmd_send(Connection &conn, const App &app) {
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

  std::string message = lines | std::views::drop(2) |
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
}

bool cmd_list(Connection &conn, const App &app) {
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

  for (auto [i, mail_id] : std::views::enumerate(*mails)) {
    auto mail = DataManager::get_mail_deserialized(app.dir, user, mail_id);

    // NOTE: If mail was not obtained display it as corrupted
    if (!mail) {
      response_msg += std::format("{}: <corrupted>", i);
      continue;
    }

    response_msg += std::format("{}: {}\n", i + 1, std::move(mail->subject));
  }

  send_str(conn.fd, response_msg);

  return true;
}

bool cmd_read(Connection &conn, const App &app) {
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
}

bool cmd_del(Connection &conn, const App &app) {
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

  auto parsed_int = parse_int(lines.at(0));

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
    std::println(std::cerr, "Failed to delete mail {} for user {}", mail_name,
                 user);
    return true;
  }

  send_str(conn.fd, "OK");

  return true;
}

bool cmd_login(Connection &conn, const App &app) {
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
}
} // namespace

void register_cmds(CmdManager &cmd_manager) {
  cmd_manager.register_command(std::string("send"), cmd_send);
  cmd_manager.register_command(std::string("list"), cmd_list);
  cmd_manager.register_command(std::string("read"), cmd_read);
  cmd_manager.register_command(std::string("del"), cmd_del);
  cmd_manager.register_command(std::string("quit"),
                               [](Connection &, const App &) { return false; });
  cmd_manager.register_command(std::string("login"), cmd_login);
}

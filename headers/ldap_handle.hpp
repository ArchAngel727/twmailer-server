#pragma once

#include <ldap.h>
#include <string>
#include <utility>

struct LDAPHandle {
  LDAP *ldap = nullptr;

public:
  LDAPHandle() = default;

  LDAPHandle(const LDAPHandle &) = delete;
  LDAPHandle &operator=(const LDAPHandle &) = delete;

  LDAPHandle(LDAPHandle &&other) noexcept
      : ldap(std::exchange(other.ldap, nullptr)) {}

  LDAPHandle &operator=(LDAPHandle &&) noexcept;

  ~LDAPHandle();
  bool init();
};

bool check_credentials(const std::string username, const std::string password);

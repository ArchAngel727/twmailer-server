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

  LDAPHandle &operator=(LDAPHandle &&other) noexcept {
    if (this != &other) {
      if (ldap) {
        ldap_unbind_ext_s(ldap, nullptr, nullptr);
      }

      ldap = std::exchange(other.ldap, nullptr);
    }

    return *this;
  }

  ~LDAPHandle();
  bool init();
};

bool check_credentials(const std::string username, const std::string password);

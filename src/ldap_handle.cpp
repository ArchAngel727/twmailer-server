#include "../headers/ldap_handle.hpp"
#include <iostream>
#include <ldap.h>
#include <print>

LDAPHandle::~LDAPHandle() {
  // NOTE: ldap cleanup
  if (ldap) {
    ldap_unbind_ext_s(ldap, nullptr, nullptr);
    ldap = nullptr;
  }
}

LDAPHandle &LDAPHandle::operator=(LDAPHandle &&other) noexcept {
  if (this != &other) {
    if (ldap) {
      ldap_unbind_ext_s(ldap, nullptr, nullptr);
    }

    ldap = std::exchange(other.ldap, nullptr);
  }

  return *this;
}

bool LDAPHandle::init() {
  // NOTE: Initialise ldap
  int rc = ldap_initialize(&ldap, "ldap://ldap.technikum-wien.at");
  if (rc != LDAP_SUCCESS) {
    std::println(std::cerr, "ldap init: {}", ldap_err2string(rc));
    return false;
  }

  // NOTE: Set ldap options
  int ldap_version = LDAP_VERSION3;
  ldap_set_option(ldap, LDAP_OPT_PROTOCOL_VERSION, &ldap_version);
  ldap_set_option(ldap, LDAP_OPT_REFERRALS, LDAP_OPT_OFF);

  // NOTE: Upgrade to tls
  rc = ldap_start_tls_s(ldap, nullptr, nullptr);
  if (rc != LDAP_SUCCESS) {
    std::println(std::cerr, "ldap tls: {}", ldap_err2string(rc));

    ldap_unbind_ext_s(ldap, nullptr, nullptr);
    ldap = nullptr;

    return false;
  }

  return true;
}

bool check_credentials(const std::string username, const std::string password) {
  std::string bind_dn =
      std::format("uid={},ou=people,dc=technikum-wien,dc=at", username);

  berval credentials;
  credentials.bv_val = const_cast<char *>(password.c_str());
  credentials.bv_len = password.length();
  LDAPHandle handle;

  if (!handle.init()) {
    return false;
  }

  // NOTE: Bind to server
  int rc = ldap_sasl_bind_s(handle.ldap, bind_dn.c_str(), LDAP_SASL_SIMPLE,
                            &credentials, nullptr, nullptr, nullptr);

  if (rc != LDAP_SUCCESS) {
    if (rc != LDAP_INVALID_CREDENTIALS) {
      std::println(std::cerr, "ldap bind: {}", ldap_err2string(rc));
    }

    return false;
  }

  return true;
}

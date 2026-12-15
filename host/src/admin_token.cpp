/**
 * @file src/admin_token.cpp
 * @brief Definitions for the admin panel's local bearer token.
 */
// standard includes
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <stop_token>
#include <thread>

// local includes
#include "admin_token.h"
#include "crypto.h"
#include "logging.h"
#include "utility.h"

#ifdef _WIN32
  #include <windows.h>
  #include <aclapi.h>
  #include <sddl.h>
  #include <wtsapi32.h>

namespace platf {
  // Defined in platform/windows/misc.cpp.
  HANDLE retrieve_users_token(bool elevated);
  bool is_running_as_system();
}  // namespace platf
#endif

using namespace std::literals;

namespace admin_token {
  namespace {
    std::mutex token_mutex;
    std::string token_value;
    std::jthread acl_watcher;

    constexpr auto bearer_prefix = "Bearer "sv;
  }  // namespace

  bool constant_time_equal(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
      return false;
    }
    unsigned char diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
      diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
  }

  bool is_loopback(const boost::asio::ip::address &address) {
    if (address.is_v4()) {
      return address.to_v4().is_loopback();
    }
    auto v6 = address.to_v6();
    if (v6.is_v4_mapped()) {
      return boost::asio::ip::make_address_v4(boost::asio::ip::v4_mapped, v6).is_loopback();
    }
    return v6.is_loopback();
  }

  bool authorize(std::string_view authorization, const boost::asio::ip::address &remote, std::string_view expected) {
    if (expected.empty() || !is_loopback(remote)) {
      return false;
    }
    if (authorization.size() <= bearer_prefix.size() || authorization.substr(0, bearer_prefix.size()) != bearer_prefix) {
      return false;
    }
    return constant_time_equal(authorization.substr(bearer_prefix.size()), expected);
  }

  std::filesystem::path file_path() {
#ifdef _WIN32
    if (const wchar_t *override_path = _wgetenv(L"VESSEL_ADMIN_TOKEN_FILE"); override_path && *override_path) {
      return override_path;
    }
    const wchar_t *program_data = _wgetenv(L"ProgramData");
    return std::filesystem::path(program_data ? program_data : L"C:\\ProgramData") / L"Vessel" / L"admin.token";
#else
    if (const char *override_path = std::getenv("VESSEL_ADMIN_TOKEN_FILE"); override_path && *override_path) {
      return override_path;
    }
    const char *home = std::getenv("HOME");
    return std::filesystem::path(home ? home : "/tmp") / ".config" / "vessel" / "admin.token";
#endif
  }

#ifdef _WIN32
  namespace {
    /**
     * @brief SID of the interactive console user as a string, empty when nobody is logged in.
     *
     * Under vessel-svc the host runs as SYSTEM, so the console user comes from
     * the session's token, the same one the tray uses to launch processes. A
     * host started by hand already runs as that user.
     */
    std::string console_user_sid() {
      HANDLE token = nullptr;
      bool owned = false;
      if (platf::is_running_as_system()) {
        token = platf::retrieve_users_token(false);
        owned = true;
      } else if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        owned = true;
      }
      if (!token) {
        return {};
      }
      auto close = util::fail_guard([&]() {
        if (owned) {
          CloseHandle(token);
        }
      });
      DWORD len = 0;
      GetTokenInformation(token, TokenUser, nullptr, 0, &len);
      std::vector<std::uint8_t> buf(len);
      if (!len || !GetTokenInformation(token, TokenUser, buf.data(), len, &len)) {
        return {};
      }
      auto *user = reinterpret_cast<TOKEN_USER *>(buf.data());
      LPSTR sid_str = nullptr;
      if (!ConvertSidToStringSidA(user->User.Sid, &sid_str)) {
        return {};
      }
      std::string sid = sid_str;
      LocalFree(sid_str);
      return sid;
    }

    /**
     * @brief Protected DACL: SYSTEM and Administrators full control, the console user read.
     */
    std::string build_sddl(const std::string &user_sid) {
      std::string sddl = "D:P(A;;FA;;;SY)(A;;FA;;;BA)";
      if (!user_sid.empty() && user_sid != "S-1-5-18") {
        sddl += "(A;;FR;;;" + user_sid + ")";
      }
      return sddl;
    }

    bool apply_acl(const std::filesystem::path &path, const std::string &user_sid) {
      PSECURITY_DESCRIPTOR sd = nullptr;
      if (!ConvertStringSecurityDescriptorToSecurityDescriptorA(build_sddl(user_sid).c_str(), SDDL_REVISION_1, &sd, nullptr)) {
        return false;
      }
      auto free_sd = util::fail_guard([&]() {
        LocalFree(sd);
      });
      BOOL present = FALSE, defaulted = FALSE;
      PACL dacl = nullptr;
      GetSecurityDescriptorDacl(sd, &present, &dacl, &defaulted);
      auto err = SetNamedSecurityInfoW(const_cast<wchar_t *>(path.c_str()), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, nullptr, nullptr, dacl, nullptr);
      return err == ERROR_SUCCESS;
    }

    /**
     * @brief Create the file with its final DACL already in place, so there is no window
     * in which the inherited ProgramData ACL lets every local user read it.
     */
    bool write_token_file(const std::filesystem::path &path, const std::string &token, const std::string &user_sid) {
      std::error_code ec;
      std::filesystem::create_directories(path.parent_path(), ec);
      DeleteFileW(path.c_str());

      PSECURITY_DESCRIPTOR sd = nullptr;
      if (!ConvertStringSecurityDescriptorToSecurityDescriptorA(build_sddl(user_sid).c_str(), SDDL_REVISION_1, &sd, nullptr)) {
        return false;
      }
      auto free_sd = util::fail_guard([&]() {
        LocalFree(sd);
      });
      SECURITY_ATTRIBUTES sa {sizeof(sa), sd, FALSE};
      HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, &sa, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
      if (file == INVALID_HANDLE_VALUE) {
        return false;
      }
      DWORD written = 0;
      bool ok = WriteFile(file, token.data(), static_cast<DWORD>(token.size()), &written, nullptr) && written == token.size();
      CloseHandle(file);
      return ok;
    }

    /**
     * @brief Re-grant read to whoever holds the console, so a host that started before
     * login, or a fast user switch, still leaves the token readable by the person at the desk.
     */
    void watch_console(std::stop_token stop, std::filesystem::path path, std::string granted) {
      std::mutex m;
      std::condition_variable_any cv;
      while (!stop.stop_requested()) {
        {
          std::unique_lock lk(m);
          cv.wait_for(lk, stop, 5s, [] {
            return false;
          });
        }
        if (stop.stop_requested()) {
          break;
        }
        auto sid = console_user_sid();
        if (sid != granted) {
          if (apply_acl(path, sid)) {
            BOOST_LOG(info) << "Admin token readable by console user ["sv << (sid.empty() ? "none"s : sid) << ']';
            granted = sid;
          } else {
            BOOST_LOG(warning) << "Couldn't update the admin token ACL: "sv << GetLastError();
          }
        }
      }
    }
  }  // namespace
#endif

  void init() {
    auto token = util::hex(crypto::rand(32)).to_string();
    auto path = file_path();
    bool written = false;
#ifdef _WIN32
    if (acl_watcher.joinable()) {
      acl_watcher.request_stop();
      acl_watcher.join();
    }
    auto sid = console_user_sid();
    written = write_token_file(path, token, sid);
    if (written) {
      acl_watcher = std::jthread(watch_console, path, sid);
    }
#else
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::filesystem::remove(path, ec);
    {
      std::ofstream out(path, std::ios::binary | std::ios::trunc);
      std::filesystem::permissions(path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, ec);
      out << token;
      written = out.good() && !ec;
    }
#endif
    std::lock_guard lk(token_mutex);
    if (written) {
      token_value = token;
      BOOST_LOG(info) << "Admin token written to ["sv << path.string() << ']';
    } else {
      // Without a file nobody can learn the token, so leave token auth off entirely.
      token_value.clear();
      BOOST_LOG(warning) << "Couldn't write the admin token to ["sv << path.string() << "]; admin panel token auth is disabled"sv;
    }
  }

  std::string current() {
    std::lock_guard lk(token_mutex);
    return token_value;
  }
}  // namespace admin_token

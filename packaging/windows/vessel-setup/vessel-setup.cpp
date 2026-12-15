// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

// vessel-setup: the installer's hook binary. Forge hooks can only run a
// digest-pinned payload member with argv, never a script, so every machine
// change the old NSIS .bat files made goes through this one executable.
//
// Links statically against nothing but the OS: the pre_install hook runs before
// the rest of the payload is on disk, and on an upgrade the copy that is there
// belongs to the previous version.
//
// The install root is derived from this binary's own path (tools\..), not from
// the working directory, so a hook run from anywhere acts on the right tree.

#include <windows.h>
#include <setupapi.h>
#include <tlhelp32.h>

#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kService[] = L"VesselService";
constexpr wchar_t kFirewallRule[] = L"Vessel";
constexpr wchar_t kSudoVdaHwid[] = L"root\\sudomaker\\sudovda";
constexpr wchar_t kDisplayClassGuid[] = L"4D36E968-E325-11CE-BFC1-08002BE10318";

std::wstring g_root;

void log(const wchar_t* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fwprintf(stdout, L"vessel-setup: ");
    vfwprintf(stdout, fmt, ap);
    fwprintf(stdout, L"\n");
    fflush(stdout);
    va_end(ap);
}

std::wstring system_dir() {
    wchar_t buf[MAX_PATH];
    const UINT n = GetSystemDirectoryW(buf, MAX_PATH);
    return std::wstring(buf, n);
}

bool exists(const std::wstring& path) {
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring install_root() {
    wchar_t buf[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    std::wstring path(buf, n);
    // <root>\tools\vessel-setup.exe
    for (int i = 0; i < 2; ++i) {
        const size_t cut = path.find_last_of(L'\\');
        if (cut == std::wstring::npos) return path;
        path.resize(cut);
    }
    return path;
}

std::wstring quote(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        if (c == L'"') out.append(slashes * 2 + 1, L'\\');
        else out.append(slashes, L'\\');
        slashes = 0;
        out.push_back(c);
    }
    out.append(slashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}

// Runs an absolute-path executable with argv and returns its exit code, or -1
// when it could not be started. No shell and no PATH search.
int run(const std::wstring& exe, const std::vector<std::wstring>& args, DWORD timeout_ms = 120000) {
    std::wstring cmd = quote(exe);
    for (const auto& a : args) cmd += L" " + quote(a);
    log(L"run %ls", cmd.c_str());
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    const size_t cut = exe.find_last_of(L'\\');
    const std::wstring cwd = cut == std::wstring::npos ? g_root : exe.substr(0, cut);
    if (!CreateProcessW(exe.c_str(), buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        cwd.c_str(), &si, &pi)) {
        log(L"cannot start %ls (error %lu)", exe.c_str(), GetLastError());
        return -1;
    }
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, timeout_ms) == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 258);
        code = 258;
    } else {
        GetExitCodeProcess(pi.hProcess, &code);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    log(L"  exit %lu", code);
    return static_cast<int>(code);
}

// Stops a service and waits for STOPPED: ControlService succeeding only means
// the request was accepted, and files stay locked until the process is gone.
void stop_service(const wchar_t* name, DWORD wait_ms = 60000) {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return;
    SC_HANDLE svc = OpenServiceW(scm, name, SERVICE_STOP | SERVICE_QUERY_STATUS);
    if (!svc) {
        CloseServiceHandle(scm);
        return;
    }
    SERVICE_STATUS st{};
    if (QueryServiceStatus(svc, &st) && st.dwCurrentState != SERVICE_STOPPED) {
        log(L"stopping %ls", name);
        ControlService(svc, SERVICE_CONTROL_STOP, &st);
        const ULONGLONG deadline = GetTickCount64() + wait_ms;
        while (QueryServiceStatus(svc, &st) && st.dwCurrentState != SERVICE_STOPPED &&
               GetTickCount64() < deadline) {
            Sleep(250);
        }
        log(L"%ls is %ls", name, st.dwCurrentState == SERVICE_STOPPED ? L"stopped" : L"still running");
    }
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
}

bool starts_with_ci(const std::wstring& s, const std::wstring& prefix) {
    return s.size() >= prefix.size() &&
           CompareStringOrdinal(s.c_str(), static_cast<int>(prefix.size()), prefix.c_str(),
                                static_cast<int>(prefix.size()), TRUE) == CSTR_EQUAL;
}

// Terminates any process whose image lives under the install root. Matching on
// path rather than name leaves an Apollo install's processes alone.
void kill_tree_processes() {
    const std::wstring prefix = g_root + L"\\";
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    const DWORD self = GetCurrentProcessId();
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        if (pe.th32ProcessID == self) continue;
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE,
                               pe.th32ProcessID);
        if (!p) continue;
        wchar_t image[MAX_PATH * 2];
        DWORD len = static_cast<DWORD>(std::size(image));
        if (QueryFullProcessImageNameW(p, 0, image, &len) && starts_with_ci(std::wstring(image, len), prefix) &&
            !starts_with_ci(std::wstring(image, len), prefix + L".lw\\")) {
            log(L"terminating %ls (pid %lu)", image, pe.th32ProcessID);
            TerminateProcess(p, 1);
            WaitForSingleObject(p, 10000);
        }
        CloseHandle(p);
    }
    CloseHandle(snap);
}

int cmd_stop() {
    stop_service(kService);
    kill_tree_processes();
    // FrameServer holds vessel-camera.dll loaded while any app has the camera
    // open; it restarts on demand, so stopping it is the cheap way to unlock it.
    if (exists(g_root + L"\\drivers\\vcam\\vessel-camera.dll")) {
        stop_service(L"FrameServerMonitor", 20000);
        stop_service(L"FrameServer", 20000);
    }
    return 0;
}

// %ProgramData%\Vessel, which holds config\ and admin.token. Outside the
// install directory on purpose: Forge removes that whole tree on uninstall.
std::wstring data_root() {
    wchar_t buf[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"ProgramData", buf, MAX_PATH);
    const std::wstring base = (n > 0 && n < MAX_PATH) ? std::wstring(buf, n) : L"C:\\ProgramData";
    return base + L"\\Vessel";
}

// Creates the config directory and the credentials directory. Nothing is
// written into either: vessel.exe generates its defaults on first start (or
// copies the pre-ProgramData config from <install>\config), and an existing
// config is never touched, which is what keeps an upgrade from resetting
// settings or pairing.
int cmd_config() {
    const std::wstring icacls = system_dir() + L"\\icacls.exe";
    const std::wstring vessel = data_root();
    const std::wstring config = vessel + L"\\config";
    const std::wstring creds = config + L"\\credentials";
    CreateDirectoryW(vessel.c_str(), nullptr);
    const bool fresh_config = !exists(config);
    CreateDirectoryW(config.c_str(), nullptr);
    if (fresh_config) {
        // ProgramData lets every user create files in subfolders. Replace that
        // with what Program Files gave the old location: Administrators and
        // SYSTEM full, Users read.
        run(icacls, {config, L"/inheritance:r"});
        run(icacls, {config, L"/grant:r", L"*S-1-5-32-544:(OI)(CI)(F)"});
        run(icacls, {config, L"/grant:r", L"*S-1-5-18:(OI)(CI)(F)"});
        run(icacls, {config, L"/grant:r", L"*S-1-5-32-545:(OI)(CI)(RX)"});
    }
    const bool fresh_creds = !exists(creds);
    CreateDirectoryW(creds.c_str(), nullptr);
    if (fresh_creds) {
        // SIDs, because group names are localized: Administrators full, Users read.
        run(icacls, {creds, L"/inheritance:r"});
        run(icacls, {creds, L"/grant:r", L"*S-1-5-32-544:(OI)(CI)(F)"});
        run(icacls, {creds, L"/grant:r", L"*S-1-5-18:(OI)(CI)(F)"});
        run(icacls, {creds, L"/grant:r", L"*S-1-5-32-545:(R)"});
    }
    return 0;
}

int cmd_firewall(const std::wstring& verb) {
    const std::wstring netsh = system_dir() + L"\\netsh.exe";
    const std::wstring name = std::wstring(L"name=") + kFirewallRule;
    // Delete first so an upgrade or a repeat install does not stack duplicates.
    run(netsh, {L"advfirewall", L"firewall", L"delete", L"rule", name});
    if (verb == L"remove") return 0;
    const std::wstring program = L"program=" + g_root + L"\\vessel.exe";
    int rc = 0;
    for (const wchar_t* proto : {L"protocol=tcp", L"protocol=udp"}) {
        if (run(netsh, {L"advfirewall", L"firewall", L"add", L"rule", name, L"dir=in", L"action=allow", proto,
                        program, L"enable=yes"}) != 0) {
            rc = 1;
        }
    }
    return rc;
}

bool sudovda_present() {
    HDEVINFO set = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) return false;
    bool found = false;
    SP_DEVINFO_DATA dev{};
    dev.cbSize = sizeof(dev);
    for (DWORD i = 0; !found && SetupDiEnumDeviceInfo(set, i, &dev); ++i) {
        wchar_t ids[1024]{};
        if (!SetupDiGetDeviceRegistryPropertyW(set, &dev, SPDRP_HARDWAREID, nullptr,
                                               reinterpret_cast<BYTE*>(ids), sizeof(ids) - sizeof(wchar_t),
                                               nullptr)) {
            continue;
        }
        for (const wchar_t* id = ids; *id; id += wcslen(id) + 1) {
            if (!_wcsicmp(id, kSudoVdaHwid)) {
                found = true;
                break;
            }
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    return found;
}

// Mirrors drivers\sudovda\install.bat. A machine that already has the SudoVDA
// device (an Apollo install, or a previous Vessel) is left alone: reinstalling
// tears the virtual display down under whatever is using it.
int cmd_sudovda() {
    const std::wstring dir = g_root + L"\\drivers\\sudovda";
    const std::wstring nefconc = dir + L"\\nefconc.exe";
    if (!exists(nefconc) || !exists(dir + L"\\SudoVDA.inf")) {
        log(L"SudoVDA files are not in the payload; skipped");
        return 0;
    }
    if (sudovda_present()) {
        log(L"SudoVDA device already present; left as is");
        return 0;
    }
    const std::wstring certutil = system_dir() + L"\\certutil.exe";
    const std::wstring cer = dir + L"\\sudovda.cer";
    run(certutil, {L"-addstore", L"-f", L"root", cer});
    run(certutil, {L"-addstore", L"-f", L"TrustedPublisher", cer});
    run(nefconc, {L"--create-device-node", L"--class-name", L"Display", L"--class-guid", kDisplayClassGuid,
                  L"--hardware-id", kSudoVdaHwid});
    return run(nefconc, {L"--install-driver", L"--inf-path", dir + L"\\SudoVDA.inf"}) == 0 ? 0 : 1;
}

int cmd_camera(const std::wstring& verb) {
    const std::wstring tool = g_root + L"\\drivers\\vcam\\vessel-camera-register.exe";
    if (!exists(tool)) {
        log(L"vessel-camera-register.exe is not in the payload; skipped");
        return 0;
    }
    // Registration fails against a FrameServer that has the previous DLL loaded.
    stop_service(L"FrameServerMonitor", 20000);
    stop_service(L"FrameServer", 20000);
    if (verb == L"remove") return run(tool, {L"--remove"}) == 0 ? 0 : 1;
    return run(tool, {}) == 0 ? 0 : 1;
}

// Deletes VesselService if it is still registered after Forge's own removal,
// which only deletes services the install created. One registered by the
// guarded swap script before any installer existed would otherwise outlive
// the files it points at.
int cmd_service_remove() {
    stop_service(kService);
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return 0;
    SC_HANDLE svc = OpenServiceW(scm, kService, DELETE);
    if (svc) {
        log(L"deleting %ls", kService);
        DeleteService(svc);
        CloseServiceHandle(svc);
    }
    CloseServiceHandle(scm);
    return 0;
}

// Deletes admin.token. The host writes a fresh one at every start, so nothing
// is lost; config\ beside it is deliberately kept.
int cmd_token_remove() {
    const std::wstring token = data_root() + L"\\admin.token";
    if (exists(token)) {
        log(L"deleting %ls", token.c_str());
        if (!DeleteFileW(token.c_str())) {
            log(L"could not delete %ls (error %lu)", token.c_str(), GetLastError());
            return 1;
        }
    }
    return 0;
}

int usage() {
    fwprintf(stderr,
             L"usage: vessel-setup stop | config | firewall add|remove | sudovda install |\n"
             L"                    camera register|remove | service remove | token remove\n");
    return 2;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    g_root = install_root();
    if (argc < 2) return usage();
    const std::wstring cmd = argv[1];
    const std::wstring verb = argc > 2 ? argv[2] : L"";
    log(L"%ls %ls (root %ls)", cmd.c_str(), verb.c_str(), g_root.c_str());
    if (cmd == L"stop") return cmd_stop();
    if (cmd == L"config") return cmd_config();
    if (cmd == L"firewall" && (verb == L"add" || verb == L"remove")) return cmd_firewall(verb);
    if (cmd == L"sudovda" && verb == L"install") return cmd_sudovda();
    if (cmd == L"camera" && (verb == L"register" || verb == L"remove")) return cmd_camera(verb);
    if (cmd == L"service" && verb == L"remove") return cmd_service_remove();
    if (cmd == L"token" && verb == L"remove") return cmd_token_remove();
    return usage();
}

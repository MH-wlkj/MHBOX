#include "win_sys.h"

#include <dwmapi.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wininet.h>

#include <cstdio>
#include <vector>

namespace mhbox {
namespace WinSys {

namespace {

constexpr const wchar_t* kInetSettingsKey =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings";
constexpr const wchar_t* kRunKey =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kRunValueName = L"MHBOX";
constexpr const wchar_t* kDefaultBypass =
    L"localhost;127.*;10.*;172.16.*;172.17.*;172.18.*;172.19.*;172.20.*;172.21.*;"
    L"172.22.*;172.23.*;172.24.*;172.25.*;172.26.*;172.27.*;172.28.*;172.29.*;"
    L"172.30.*;172.31.*;192.168.*;<local>";

void notifyInternetSettingsChanged() {
    InternetSetOptionW(nullptr, INTERNET_OPTION_SETTINGS_CHANGED, nullptr, 0);
    InternetSetOptionW(nullptr, INTERNET_OPTION_REFRESH, nullptr, 0);
}

bool readRegDword(HKEY root, const wchar_t* subKey, const wchar_t* name, DWORD& out) {
    DWORD type = 0;
    DWORD size = sizeof(DWORD);
    return RegGetValueW(root, subKey, name, RRF_RT_REG_DWORD, &type, &out, &size) == ERROR_SUCCESS;
}

bool readRegString(HKEY root, const wchar_t* subKey, const wchar_t* name, std::wstring& out) {
    DWORD size = 0;
    if (RegGetValueW(root, subKey, name, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS || size == 0) {
        return false;
    }
    std::wstring buf(size / sizeof(wchar_t), L'\0');
    if (RegGetValueW(root, subKey, name, RRF_RT_REG_SZ, nullptr, buf.data(), &size) != ERROR_SUCCESS) {
        return false;
    }
    while (!buf.empty() && buf.back() == L'\0') buf.pop_back();
    out = std::move(buf);
    return true;
}

} // namespace

bool fileExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

uint64_t getFileSizeBytes(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
    return (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
}

std::wstring getExePath() {
    std::vector<wchar_t> buf(MAX_PATH, L'\0');
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0) return L"";
        if (n < buf.size() - 1) {
            return std::wstring(buf.data(), n);
        }
        buf.resize(buf.size() * 2);
    }
}

std::wstring getExeDir() {
    std::wstring exe = getExePath();
    size_t pos = exe.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"." : exe.substr(0, pos);
}

std::wstring getDataDir() {
    static std::wstring cached;
    if (!cached.empty()) return cached;

    std::wstring candidate = getExeDir() + L"\\data";
    CreateDirectoryW(candidate.c_str(), nullptr);
    std::wstring probe = candidate + L"\\.probe";
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
        cached = candidate;
        return cached;
    }

    wchar_t appData[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, appData))) {
        std::wstring fallback = std::wstring(appData) + L"\\MHBOX";
        CreateDirectoryW(fallback.c_str(), nullptr);
        cached = fallback;
        return cached;
    }

    wchar_t tmp[MAX_PATH]{};
    DWORD n = GetTempPathW(MAX_PATH, tmp);
    std::wstring fallback = (n > 0 ? std::wstring(tmp, n) : L".\\") + L"MHBOX";
    CreateDirectoryW(fallback.c_str(), nullptr);
    cached = fallback;
    return cached;
}

std::wstring resolveCorePath() {
    std::wstring exeDir = getExeDir();
    std::vector<std::wstring> candidates = {
        exeDir + L"\\core\\sing-box.exe",
        L"D:\\dev\\projects\\778proxy\\core\\windows\\sing-box.exe",
        exeDir + L"\\..\\..\\core\\windows\\sing-box.exe",
    };
    for (const auto& c : candidates) {
        if (fileExists(c)) return c;
    }
    return L"";
}

bool hasWintunDriver() {
    std::wstring core = resolveCorePath();
    if (core.empty()) return false;
    size_t pos = core.find_last_of(L"\\/");
    std::wstring dir = pos == std::wstring::npos ? L"." : core.substr(0, pos);
    return fileExists(dir + L"\\wintun.dll");
}

RuleSetPaths resolveRuleSetPaths() {
    std::vector<std::wstring> dirs;
    dirs.push_back(getDataDir() + L"\\rules");
    std::wstring core = resolveCorePath();
    if (!core.empty()) {
        size_t pos = core.find_last_of(L"\\/");
        std::wstring coreDir = pos == std::wstring::npos ? L"." : core.substr(0, pos);
        dirs.push_back(coreDir + L"\\rules");
    }
    dirs.push_back(getExeDir() + L"\\core\\rules");
    dirs.push_back(L"D:\\dev\\projects\\778proxy\\core\\windows\\rules");

    auto findOne = [&](const wchar_t* name) -> std::string {
        for (const auto& d : dirs) {
            std::wstring p = d + L"\\" + name;
            if (fileExists(p) && getFileSizeBytes(p) > 100) {
                return wideToUtf8(p);
            }
        }
        return "";
    };

    RuleSetPaths out;
    out.geositePrivate = findOne(L"geosite-private.srs");
    out.geositeCn = findOne(L"geosite-cn.srs");
    out.geoipCn = findOne(L"geoip-cn.srs");
    return out;
}

std::string getRuleSetUpdatedDate() {
    RuleSetPaths paths = resolveRuleSetPaths();
    if (paths.geositeCn.empty()) return "";
    WIN32_FILE_ATTRIBUTE_DATA data{};
    std::wstring w = utf8ToWide(paths.geositeCn);
    if (!GetFileAttributesExW(w.c_str(), GetFileExInfoStandard, &data)) return "";
    SYSTEMTIME utc{}, local{};
    if (!FileTimeToSystemTime(&data.ftLastWriteTime, &utc)) return "";
    if (!SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) local = utc;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", local.wYear, local.wMonth, local.wDay);
    return buf;
}

bool isAdministrator() {
    BOOL isMember = FALSE;
    SID_IDENTIFIER_AUTHORITY ntAuth = SECURITY_NT_AUTHORITY;
    PSID adminGroup = nullptr;
    if (AllocateAndInitializeSid(&ntAuth, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                 DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &adminGroup)) {
        CheckTokenMembership(nullptr, adminGroup, &isMember);
        FreeSid(adminGroup);
    }
    return isMember == TRUE;
}

bool relaunchAsAdmin(bool autoConnect) {
    std::wstring exe = getExePath();
    std::wstring params = autoConnect ? L"--auto-connect" : L"";
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.lpVerb = L"runas";
    sei.lpFile = exe.c_str();
    sei.lpParameters = params.empty() ? nullptr : params.c_str();
    sei.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&sei) == TRUE;
}

bool isLaunchAtStartupEnabled() {
    std::wstring val;
    if (!readRegString(HKEY_CURRENT_USER, kRunKey, kRunValueName, val)) return false;
    return !val.empty();
}

bool setLaunchAtStartup(bool enabled) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    LONG rc = ERROR_SUCCESS;
    if (enabled) {
        std::wstring cmd = L"\"" + getExePath() + L"\" --minimized";
        rc = RegSetValueExW(hKey, kRunValueName, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(cmd.c_str()),
                            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        rc = RegDeleteValueW(hKey, kRunValueName);
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    }
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS;
}

bool createDesktopShortcut(std::wstring& outPath, std::wstring& outErr) {
    wchar_t desktop[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, desktop))) {
        outErr = L"无法定位桌面目录";
        return false;
    }
    outPath = std::wstring(desktop) + L"\\MHBOX.lnk";
    std::wstring exe = getExePath();
    std::wstring dir = getExeDir();

    IShellLinkW* psl = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IShellLinkW, reinterpret_cast<void**>(&psl));
    if (FAILED(hr) || !psl) {
        outErr = L"创建快捷方式对象失败";
        return false;
    }
    psl->SetPath(exe.c_str());
    psl->SetWorkingDirectory(dir.c_str());
    psl->SetDescription(L"MHBOX");
    psl->SetIconLocation(exe.c_str(), 0);

    IPersistFile* ppf = nullptr;
    hr = psl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&ppf));
    if (SUCCEEDED(hr) && ppf) {
        hr = ppf->Save(outPath.c_str(), TRUE);
        ppf->Release();
    }
    psl->Release();
    if (FAILED(hr)) {
        outErr = L"保存快捷方式失败";
        return false;
    }
    return true;
}

bool enableSystemProxy(const std::string& host, int port) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kInetSettingsKey, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD enable = 1;
    std::wstring server = utf8ToWide(host + ":" + std::to_string(port));
    RegSetValueExW(hKey, L"ProxyEnable", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&enable), sizeof(enable));
    RegSetValueExW(hKey, L"ProxyServer", 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(server.c_str()),
                   static_cast<DWORD>((server.size() + 1) * sizeof(wchar_t)));
    RegSetValueExW(hKey, L"ProxyOverride", 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(kDefaultBypass),
                   static_cast<DWORD>((wcslen(kDefaultBypass) + 1) * sizeof(wchar_t)));
    RegCloseKey(hKey);
    notifyInternetSettingsChanged();
    return true;
}

bool disableSystemProxy() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kInetSettingsKey, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD enable = 0;
    RegSetValueExW(hKey, L"ProxyEnable", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&enable), sizeof(enable));
    RegCloseKey(hKey);
    notifyInternetSettingsChanged();
    return true;
}

void disableSystemProxyIfManaged(const std::set<int>& ports) {
    if (ports.empty()) return;
    DWORD enabled = 0;
    if (!readRegDword(HKEY_CURRENT_USER, kInetSettingsKey, L"ProxyEnable", enabled) || enabled == 0) {
        return;
    }
    std::wstring server;
    if (!readRegString(HKEY_CURRENT_USER, kInetSettingsKey, L"ProxyServer", server)) {
        return;
    }
    for (int port : ports) {
        std::wstring needle = L"127.0.0.1:" + std::to_wstring(port);
        std::wstring needleLocal = L"localhost:" + std::to_wstring(port);
        if (server.find(needle) != std::wstring::npos || server.find(needleLocal) != std::wstring::npos) {
            disableSystemProxy();
            break;
        }
    }
}

bool copyTextToClipboard(HWND hwnd, const std::wstring& text) {
    if (!OpenClipboard(hwnd)) return false;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hMem) {
        CloseClipboard();
        return false;
    }
    void* ptr = GlobalLock(hMem);
    if (ptr) {
        memcpy(ptr, text.c_str(), bytes);
        GlobalUnlock(hMem);
        SetClipboardData(CF_UNICODETEXT, hMem);
    } else {
        GlobalFree(hMem);
    }
    CloseClipboard();
    return true;
}

std::wstring readTextFromClipboard(HWND hwnd) {
    if (!OpenClipboard(hwnd)) return L"";
    std::wstring out;
    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    if (hData) {
        const wchar_t* text = static_cast<const wchar_t*>(GlobalLock(hData));
        if (text) {
            out = text;
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();
    return out;
}

std::wstring buildPowerShellProxyCommand(int port) {
    std::wstring p = std::to_wstring(port);
    return L"$env:HTTP_PROXY=\"http://127.0.0.1:" + p + L"\"; "
           L"$env:HTTPS_PROXY=\"http://127.0.0.1:" + p + L"\"; "
           L"$env:ALL_PROXY=\"socks5://127.0.0.1:" + p + L"\"";
}

bool isSystemDarkTheme() {
    DWORD val = 1;
    if (readRegDword(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", val)) {
        return val == 0;
    }
    return false;
}

void applyTitleBarTheme(HWND hwnd, bool dark) {
    BOOL useDark = dark ? TRUE : FALSE;
    // DWMWA_USE_IMMERSIVE_DARK_MODE = 20
    DwmSetWindowAttribute(hwnd, 20, &useDark, sizeof(useDark));
    // Win11 圆角: DWMWA_WINDOW_CORNER_PREFERENCE = 33, DWMWCP_ROUND = 2
    DWORD corner = 2;
    DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));
}

void trimProcessMemory() {
    SetProcessWorkingSetSize(GetCurrentProcess(),
                             static_cast<SIZE_T>(-1),
                             static_cast<SIZE_T>(-1));
}

} // namespace WinSys
} // namespace mhbox

#pragma once

#include <windows.h>

#include <set>
#include <string>

#include "models.h"

namespace mhbox {

namespace WinSys {

std::wstring getExePath();
std::wstring getExeDir();
std::wstring getDataDir();
std::wstring resolveCorePath();
bool hasWintunDriver();

RuleSetPaths resolveRuleSetPaths();
std::string getRuleSetUpdatedDate();

bool isAdministrator();
bool relaunchAsAdmin(bool autoConnect);

bool isLaunchAtStartupEnabled();
bool setLaunchAtStartup(bool enabled);
bool createDesktopShortcut(std::wstring& outPath, std::wstring& outErr);

bool enableSystemProxy(const std::string& host, int port);
bool disableSystemProxy();
void disableSystemProxyIfManaged(const std::set<int>& ports);

bool copyTextToClipboard(HWND hwnd, const std::wstring& text);
std::wstring readTextFromClipboard(HWND hwnd);
std::wstring buildPowerShellProxyCommand(int port);

bool isSystemDarkTheme();
void applyTitleBarTheme(HWND hwnd, bool dark);
void trimProcessMemory();

bool fileExists(const std::wstring& path);
uint64_t getFileSizeBytes(const std::wstring& path);

} // namespace WinSys

} // namespace mhbox

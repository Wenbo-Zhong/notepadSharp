#pragma once
#include <wx/wx.h>
#include <wx/utils.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <filesystem>
#include <string>
#include <vector>
#include "WorkflowDialog.h"
#ifdef _WIN32
#include <shlobj.h>
#endif

inline bool launchApplicationArguments(const std::vector<std::string> &arguments,std::string &error,
    const std::string &directory = {}) {
    error.clear();
    if (arguments.empty()) { error = "没有要启动的程序。"; return false; }
    std::vector<std::wstring> owned;
    for (const auto &argument : arguments) {
        if (argument.find('\0') != std::string::npos) { error = "启动参数不能包含 NUL。"; return false; }
        owned.push_back(wxString::FromUTF8(argument).ToStdWstring());
    }
    std::vector<const wchar_t *> argv;
    for (const auto &argument : owned) argv.push_back(argument.c_str());
    argv.push_back(nullptr);
    // Pass argv directly. Quotes, spaces, '$' and backticks remain literal.
    wxExecuteEnv environment; environment.cwd = wxString::FromUTF8(directory);
    if (wxExecute(argv.data(),wxEXEC_ASYNC,nullptr,directory.empty() ? nullptr : &environment) <= 0) {
        error = "无法启动程序，请检查路径和执行权限。"; return false;
    }
    return true;
}
inline std::string terminalExecutable(const std::string &name) {
    wxString result,path;
    wxGetEnv("PATH",&path);
    if (wxFindFileInPath(&result,path,wxString::FromUTF8(name)) && wxFileName::IsFileExecutable(result))
        return result.ToStdString();
    return {};
}
inline bool terminalArguments(bool powerShell,const std::string &directory,
    std::vector<std::string> &arguments,std::string &error) {
    arguments.clear(); error.clear();
    std::error_code ec;
    if (directory.find('\0') != std::string::npos || !std::filesystem::is_directory(std::filesystem::u8path(directory),ec)) {
        error = "当前文件所在目录不存在。"; return false;
    }
#ifdef _WIN32
    if (!powerShell) {
        wxString command;
        if (!wxGetEnv("COMSPEC",&command) || command.empty()) { error = "系统没有配置 COMSPEC 终端。"; return false; }
        arguments = {command.ToStdString()}; return true;
    }
    DWORD bytes = 0;
    constexpr auto key = L"SOFTWARE\\Microsoft\\PowerShell\\1\\ShellIds\\Microsoft.PowerShell";
    auto result = RegGetValueW(HKEY_LOCAL_MACHINE,key,L"Path",RRF_RT_REG_SZ,nullptr,nullptr,&bytes);
    std::vector<wchar_t> path(bytes/sizeof(wchar_t)+1);
    if (result == ERROR_SUCCESS)
        result = RegGetValueW(HKEY_LOCAL_MACHINE,key,L"Path",RRF_RT_REG_SZ,nullptr,path.data(),&bytes);
    if (result != ERROR_SUCCESS) { error = "无法找到系统 PowerShell。"; return false; }
    arguments = {wxString(path.data()).ToStdString(),"-NoExit"}; return true;
#elif defined(__APPLE__)
    if (!powerShell) { arguments = {"/usr/bin/open","-a","Terminal",directory}; return true; }
    const auto executable = terminalExecutable("pwsh");
    if (executable.empty()) { error = "没有找到 PowerShell（pwsh），请安装后重试。"; return false; }
    // AppleScript receives paths as argv; quoted form protects shell metacharacters.
    arguments = {"/usr/bin/osascript","-e",
        "on run argv\n tell application \"Terminal\"\n activate\n"
        " do script \"cd -- \" & quoted form of item 1 of argv & \"; exec \" & quoted form of item 2 of argv\n"
        " end tell\nend run",directory,executable};
    return true;
#else
    const auto shell = powerShell ? terminalExecutable("pwsh") : std::string();
    if (powerShell && shell.empty()) { error = "没有找到 PowerShell（pwsh），请安装后重试。"; return false; }
    for (const auto *name : {"x-terminal-emulator","gnome-terminal","konsole","xterm"}) {
        const auto terminal = terminalExecutable(name);
        if (terminal.empty()) continue;
        arguments = {terminal};
        if (powerShell) {
            arguments.push_back(std::string(name) == "gnome-terminal" ? "--" : "-e");
            arguments.insert(arguments.end(),{shell,"-NoExit"});
        }
        return true;
    }
    error = "没有找到图形终端，请安装 x-terminal-emulator、GNOME Terminal、Konsole 或 xterm。"; return false;
#endif
}
inline bool revealFilePath(const std::string &path,std::string &error) {
    error.clear();
#ifdef _WIN32
    PIDLIST_ABSOLUTE item = nullptr;
    const auto wide = wxString::FromUTF8(path).ToStdWstring();
    HRESULT result = SHParseDisplayName(wide.c_str(),nullptr,&item,0,nullptr);
    if (SUCCEEDED(result)) { result = SHOpenFolderAndSelectItems(item,0,nullptr,0); CoTaskMemFree(item); }
    if (SUCCEEDED(result)) return true;
#elif defined(__APPLE__)
    return launchApplicationArguments({"/usr/bin/open","-R",path},error);
#endif
    std::error_code ec;
    const auto selected = std::filesystem::u8path(path);
    const auto directory = std::filesystem::is_directory(selected,ec) ? selected : selected.parent_path();
    if (wxLaunchDefaultApplication(wxString::FromUTF8(directory.u8string()))) return true;
    error = "无法在文件管理器中打开："+path; return false;
}
inline bool launchDefaultViewer(const std::string &path,std::string &error) {
    error.clear();
    if (wxLaunchDefaultApplication(wxString::FromUTF8(path))) return true;
    error = "无法通过默认程序打开："+path; return false;
}
inline bool launchWebAddress(const std::string &url,const std::string &browser,std::string &error) {
    if (!browser.empty()) {
#ifdef __APPLE__
        if (std::filesystem::u8path(browser).extension() == ".app")
            return launchApplicationArguments({"/usr/bin/open","-a",browser,url},error);
#endif
        return launchApplicationArguments({browser,url},error);
    }
    error.clear();
    if (wxLaunchDefaultBrowser(wxString::FromUTF8(url))) return true;
    error = "无法打开浏览器。"; return false;
}

#pragma once

#ifdef _WIN32
#include "StartupOptions.h"
#include "WxStrings.h"
#include "sha256.h"
#include <wx/stdpaths.h>
#include <wx/timer.h>
#include <windows.h>
#include <filesystem>
#include <functional>
#include <memory>

namespace notepadsharp::wxui {

// A single non-blocking, local-only pipe elects the first GUI instance. The
// listener only accepts file opens. It never dispatches shell commands or
// modifies the running editor's global startup/session settings.
class WindowsInstance final : private wxTimer {
    struct Handle {
        HANDLE value = INVALID_HANDLE_VALUE;
        ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
        Handle() = default;
        Handle(const Handle &) = delete;
        Handle &operator=(const Handle &) = delete;
    };
    static constexpr DWORD packetLimit = 256 * 1024;
    Handle server_;
    std::wstring identity_;
    std::function<bool()> ready_;
    std::function<void(const StartupOptions &)> open_;
    ULONGLONG connected_ = 0;
    bool answered_ = false;

    static bool ordinary(const StartupOptions &o) {
        return !o.multiInstance && !o.noSession && !o.exportFunctionList && !o.quickPrint &&
            !o.fullReadOnly && !o.savingForbidden && !o.monitoringMode && !o.openSession &&
            !o.hideTabbar && !o.alwaysOnTop && !o.hasX && !o.hasY && o.title.empty() && !o.help;
    }

    // The kernel reports the peer PID. Check its image, interactive logon
    // session and integrity level at both ends, even if the name is known.
    static std::wstring identity(DWORD pid) {
        Handle process,token;
        process.value = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        if (!process.value || !OpenProcessToken(process.value,TOKEN_QUERY,&token.value)) return {};
        TOKEN_STATISTICS stats{};
        DWORD bytes = 0, session = 0;
        alignas(TOKEN_MANDATORY_LABEL) BYTE label[sizeof(TOKEN_MANDATORY_LABEL)+SECURITY_MAX_SID_SIZE]{};
        if (!GetTokenInformation(token.value,TokenStatistics,&stats,sizeof(stats),&bytes) ||
            !GetTokenInformation(token.value,TokenIntegrityLevel,label,sizeof(label),&bytes) ||
            !ProcessIdToSessionId(pid,&session)) return {};
        PSID sid = reinterpret_cast<TOKEN_MANDATORY_LABEL *>(label)->Label.Sid;
        if (!IsValidSid(sid) || !*GetSidSubAuthorityCount(sid)) return {};
        const DWORD level = *GetSidSubAuthority(sid,*GetSidSubAuthorityCount(sid)-1);
        std::wstring image(32768,L'\0');
        DWORD size = static_cast<DWORD>(image.size());
        if (!QueryFullProcessImageNameW(process.value,0,image.data(),&size)) return {};
        image.resize(size);
        return std::to_wstring(session)+L":"+std::to_wstring(stats.AuthenticationId.HighPart)+L":"+
            std::to_wstring(stats.AuthenticationId.LowPart)+L":"+std::to_wstring(level)+L":"+image;
    }

    std::wstring pipeName(const std::string &directory) const {
        namespace fs = std::filesystem;
        wchar_t desktop[512]{};
        DWORD bytes = 0;
        if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,
                                       desktop,sizeof(desktop),&bytes)) return {};
        auto path = directory.empty() ?
            fs::path(wxStandardPaths::Get().GetUserConfigDir().ToStdWstring())/L"NotepadSharp" :
            fs::u8path(directory);
        std::error_code ec;
        path = fs::absolute(path,ec).lexically_normal();
        if (ec || path.empty()) return {};
        if (!path.has_filename() && path != path.root_path()) path = path.parent_path();
        auto key = identity_+L"|"+desktop+L"|"+path.wstring();
        CharLowerBuffW(key.data(),static_cast<DWORD>(key.size()));
        const auto digest = SHA256{}(key.data(),key.size()*sizeof(wchar_t));
        return L"\\\\.\\pipe\\NotepadSharp.Open.1."+std::wstring(digest.begin(),digest.end());
    }

    // Reuse the existing startup parser. Paths are made absolute by the
    // launching process, before the receiver's working directory can matter.
    static std::string encode(const StartupOptions &o) {
        std::string packet = "open";
        const auto add = [&](const std::string &s) {
            packet.push_back('\0'); packet += s;
        };
        if (o.readOnly) add("-ro");
        if (o.monitor) add("-monitor");
        if (o.recursive) add("-r");
        if (o.foldersAsWorkspace) add("-openFoldersAsWorkspace");
        if (!o.language.empty()) add("-l"+o.language);
        if (!o.customLanguage.empty()) add("-udl="+o.customLanguage);
        if (!o.files.empty() && o.files.front().position != UINT64_MAX)
            add("-p"+std::to_string(o.files.front().position));
        for (const auto &file : o.files) {
            std::error_code ec;
            const auto path = std::filesystem::absolute(std::filesystem::u8path(file.path),ec);
            if (ec || !path.is_absolute()) return {};
            add("--line="+std::to_string(file.line));
            add("--column="+std::to_string(file.column));
            add(path.u8string());
            if (packet.size() > packetLimit) return {};
        }
        return packet;
    }

    static bool decode(const std::string &packet,StartupOptions &o) {
        auto p = packet.find('\0');
        if (packet.substr(0,p) != "open") return false;
        std::vector<std::string> args;
        while (p != std::string::npos) {
            const auto start = p+1;
            p = packet.find('\0',start);
            args.emplace_back(packet.substr(start,p-start));
            if (args.back().empty()) return false;
        }
        std::string error;
        if (!parseStartupOptions(args,o,error) || !ordinary(o) || !o.stateDirectory.empty()) return false;
        for (const auto &file : o.files)
            if (!std::filesystem::u8path(file.path).is_absolute()) return false;
        return true;
    }

    void disconnect() {
        DisconnectNamedPipe(server_.value);
        connected_ = 0;
        answered_ = false;
    }

    void Notify() override {
        const HANDLE pipe = server_.value;
        if (!connected_) {
            if (!ConnectNamedPipe(pipe,nullptr) && GetLastError() != ERROR_PIPE_CONNECTED) {
                if (GetLastError() == ERROR_NO_DATA) disconnect();
                return;
            }
            connected_ = GetTickCount64();
        }
        DWORD length = 0;
        // Disconnecting before the client reads its acknowledgement loses it.
        if (!PeekNamedPipe(pipe,nullptr,0,nullptr,nullptr,&length) ||
            GetTickCount64()-connected_ > 4000 || length > packetLimit) {
            disconnect(); return;
        }
        if (answered_ || !length || !ready_()) return;
        ULONG pid = 0;
        if (!GetNamedPipeClientProcessId(pipe,&pid) || identity(pid) != identity_) {
            disconnect(); return;
        }
        DWORD n = 0;
        std::string packet(length,'\0');
        StartupOptions options;
        if (!ReadFile(pipe,packet.data(),length,&n,nullptr) || n != length ||
            !decode(packet,options) || !WriteFile(pipe,"1",1,&n,nullptr) || n != 1) {
            disconnect(); return;
        }
        answered_ = true;
        open_(options);
    }

public:
    bool forwardOrListen(const StartupOptions &options) {
        if (!ordinary(options)) return false;
        identity_ = identity(GetCurrentProcessId());
        if (identity_.empty()) return false;
        const auto name = pipeName(options.stateDirectory);
        if (name.empty()) return false;
        const auto until = GetTickCount64()+5000;
        Handle client;
        do {
            server_.value = CreateNamedPipeW(name.c_str(),PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
                PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|PIPE_NOWAIT|PIPE_REJECT_REMOTE_CLIENTS,
                1,64,packetLimit,0,nullptr);
            if (server_.value != INVALID_HANDLE_VALUE) return false;
            client.value = CreateFileW(name.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
                                       SECURITY_SQOS_PRESENT|SECURITY_IDENTIFICATION,nullptr);
            if (client.value != INVALID_HANDLE_VALUE) break;
            if (GetLastError() != ERROR_PIPE_BUSY) return false;
            Sleep(30);
        } while (GetTickCount64() < until);
        if (client.value == INVALID_HANDLE_VALUE) return false;
        ULONG pid = 0;
        DWORD mode = PIPE_READMODE_MESSAGE|PIPE_NOWAIT;
        if (!GetNamedPipeServerProcessId(client.value,&pid) || identity(pid) != identity_ ||
            !SetNamedPipeHandleState(client.value,&mode,nullptr,nullptr)) return false;
        const auto packet = encode(options);
        DWORD n = 0;
        if (packet.empty() || !WriteFile(client.value,packet.data(),static_cast<DWORD>(packet.size()),&n,nullptr) ||
            n != packet.size()) return false;
        AllowSetForegroundWindow(pid);
        do {
            char ack = 0;
            if (ReadFile(client.value,&ack,1,&n,nullptr)) return n == 1 && ack == '1';
            if (GetLastError() != ERROR_NO_DATA) return false;
            Sleep(20);
        } while (GetTickCount64() < until);
        // A busy or unavailable editor must not silently discard this launch.
        return false;
    }

    void listen(std::function<bool()> ready,std::function<void(const StartupOptions &)> open) {
        if (server_.value == INVALID_HANDLE_VALUE) return;
        ready_ = std::move(ready);
        open_ = std::move(open);
        Start(80);
    }
};
} // namespace notepadsharp::wxui
#endif

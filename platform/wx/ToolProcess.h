#pragma once
#include "Tools.h"
#include "ResourceLimits.h"
#include "TextEncoding.h"
#include <wx/process.h>
#include <wx/stream.h>
#include <wx/utils.h>
#include <memory>
#include <algorithm>
#include <filesystem>

// All polling and notifications run on the GUI thread. argv never passes
// through a shell. The child stdin is closed immediately.
class ToolProcess final : public wxProcess {
public:
    bool terminated = false, abandoned = false;
    int exitCode = -1;
    void OnTerminate(int, int status) override {
        if (abandoned) { delete this; return; }
        exitCode = status; terminated = true;
    }
};
class ToolSession {
    ToolProcess *process_ = nullptr;
    long pid_ = 0;
    bool finished_ = false, stopped_ = false, truncated_ = false;
    std::string stdout_, stderr_;
    ResourceLimits resources_;
    size_t limit_ = limit;
    void drain(wxInputStream *stream,bool standard) {
        if (!stream) return;
        auto &output = standard ? stdout_ : stderr_;
        char buffer[4096];
        size_t budget = 64*1024;
        while (budget && (standard ? process_->IsInputAvailable() : process_->IsErrorAvailable())) {
            stream->Read(buffer,std::min(budget,sizeof(buffer)));
            const size_t count = stream->LastRead();
            if (!count) break;
            budget -= count;
            const auto room = limit_ - stdout_.size() - stderr_.size();
            output.append(buffer,std::min(room,count));
            if (count > room) {
                truncated_ = true;
                stop();
                break;
            }
        }
    }
public:
    static constexpr size_t limit = 8*1024*1024;
    explicit ToolSession(const ResourceLimits &limits = {})
        : resources_(limits),limit_(static_cast<size_t>(ResourceLimits::mib(limits.externalOutputMiB))) {}
    ToolSession(const ToolSession &) = delete;
    ~ToolSession() {
        if (!process_) return;
        if (!process_->terminated) {
            stop();
            process_->abandoned = true;
            process_->Detach(); // OnTerminate will delete the detached object.
        } else delete process_;
    }
    bool start(const ToolInvocation &invocation,std::string &error) {
        if (process_ || invocation.argv.empty()) { error = "工具已在运行或命令为空。"; return false; }
        if (!validateResourceLimits(resources_)) { error = "外部工具资源限额无效。"; return false; }
        const auto budget = ResourceLimits::kib(resources_.externalCommandKiB);
        size_t total = invocation.argv.size()*sizeof(std::string);
        for (const auto &argument : invocation.argv) {
            std::string checked;
            total += argument.size()+1;
            if (argument.find('\0') != std::string::npos || total > budget || !TextEncoding::encode(argument,"UTF-8",checked,error)) {
                error = "工具参数无效或超过配置的命令预算。"; return false;
            }
        }
        if (invocation.argv.size() > budget/sizeof(std::string) || invocation.argv[0].empty() || invocation.directory.find('\0') != std::string::npos) {
            error = "工具程序或目录无效。"; return false;
        }
        if (!invocation.directory.empty()) {
            std::error_code ec;
            if (!std::filesystem::is_directory(std::filesystem::u8path(invocation.directory),ec) || ec) {
                error = "工具工作目录不存在。"; return false;
            }
        }
        std::vector<std::wstring> strings;
        for (const auto &arg : invocation.argv) strings.push_back(wxString::FromUTF8(arg).ToStdWstring());
        std::vector<const wchar_t *> argv;
        for (const auto &arg : strings) argv.push_back(arg.c_str());
        argv.push_back(nullptr);
        process_ = new ToolProcess;
        process_->Redirect();
        wxExecuteEnv environment; environment.cwd = wxString::FromUTF8(invocation.directory);
        pid_ = wxExecute(argv.data(),wxEXEC_ASYNC | wxEXEC_MAKE_GROUP_LEADER,process_,&environment);
        if (pid_ <= 0) {
            delete process_; process_ = nullptr;
            error = "无法启动工具。请检查程序路径和执行权限。"; return false;
        }
        process_->CloseOutput();
        return true;
    }
    void poll() {
        if (!process_ || finished_) return;
        drain(process_->GetInputStream(),true); drain(process_->GetErrorStream(),false);
        finished_ = process_->terminated && !process_->IsInputAvailable() && !process_->IsErrorAvailable();
    }
    bool stop() {
        if (!process_ || process_->terminated) return true;
        const auto result = wxProcess::Kill(static_cast<int>(pid_),wxSIGKILL,wxKILL_CHILDREN);
        // Also target the process itself: an immediate stop can arrive while
        // a Unix child is still establishing its process group.
        const auto direct = wxProcess::Kill(static_cast<int>(pid_),wxSIGKILL,wxKILL_NOCHILDREN);
        stopped_ = result == wxKILL_OK || direct == wxKILL_OK || direct == wxKILL_NO_PROCESS;
        return stopped_;
    }
    bool finished() const { return finished_; }
    bool started() const { return process_ != nullptr; }
    bool stopped() const { return stopped_; }
    bool truncated() const { return truncated_; }
    int exitCode() const { return process_ ? process_->exitCode : -1; }
    const std::string &output() const { return stdout_; }
    const std::string &errors() const { return stderr_; }
};

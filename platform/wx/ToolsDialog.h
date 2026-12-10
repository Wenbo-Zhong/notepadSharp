#pragma once
#include "Tools.h"
#include "DialogLanguage.h"
#include "NativeMessageDialog.h"
#include "ToolProcess.h"
#include "AtomicFile.h"
#include "TextEncoding.h"
#include "EditorBridge.h"
#include <wx/wx.h>
#include <wx/notebook.h>
#include <wx/filedlg.h>
#include <filesystem>
#include <functional>
#include <sstream>

class ToolOutputFrame final : public LanguageFrame {
    ToolSession session_;
    EditorBridge *stdout_ = nullptr, *stderr_ = nullptr;
    wxStaticText *status_ = nullptr;
    wxButton *stop_ = nullptr;
    wxTimer timer_;
    size_t outPosition_ = 0, errorPosition_ = 0;
    bool started_ = false;
    std::string startError_;
    static void append(EditorBridge *editor,const std::string &raw,size_t &position,bool final) {
        std::string tail = raw.substr(position), decoded,error;
        size_t consumed = 0;
        if (!TextEncoding::decodeAvailable(tail,"UTF-8",decoded,consumed,error) || (final && consumed != tail.size())) {
            decoded.clear(); consumed = tail.size();
            for (unsigned char c : tail) {
                if ((c >= 32 && c < 127) || c == '\r' || c == '\n' || c == '\t') decoded += static_cast<char>(c);
                else { decoded += "\\x"; decoded += "0123456789ABCDEF"[c>>4]; decoded += "0123456789ABCDEF"[c&15]; }
            }
        }
        if (decoded.empty()) { position += consumed; return; }
        editor->send(SCI_SETREADONLY,0,0);
        editor->send(SCI_APPENDTEXT,decoded.size(),reinterpret_cast<intptr_t>(decoded.data()));
        editor->send(SCI_SETREADONLY,1,0);
        position += consumed;
    }
    void save(const std::string &bytes,const wxString &name) {
        wxFileDialog dialog(this,"保存原始输出字节",{},name,"所有文件|*",wxFD_SAVE|wxFD_OVERWRITE_PROMPT);
        if (dialog.ShowModal() != wxID_OK) return;
        const auto selected = dialog.GetPath(); const auto path = selected.ToUTF8(); std::string error;
        if (!writeFileAtomic(std::string(path.data(),path.length()),bytes,error))
            showInterfaceMessage(this,wxString::FromUTF8(error),"输出保存",wxOK|wxICON_ERROR);
    }
public:
    ToolOutputFrame(wxWindow *parent,const ExternalTool &tool,const ToolInvocation &invocation,const ResourceLimits &limits = {})
        : LanguageFrame(parent,wxID_ANY,wxString::FromUTF8("工具输出 — "+tool.name),wxDefaultPosition,wxSize(850,580)),session_(limits),timer_(this) {
        auto *root = new wxBoxSizer(wxVERTICAL);
        auto *summary = new wxTextCtrl(this,wxID_ANY,{},wxDefaultPosition,FromDIP(wxSize(-1,90)),wxTE_MULTILINE|wxTE_READONLY);
        std::string command = "程序：" + invocation.argv.front() + "\n工作目录：" + invocation.directory;
        for (size_t i = 1; i < invocation.argv.size(); ++i) command += "\n参数 " + std::to_string(i) + "：" + invocation.argv[i];
        summary->SetValue(wxString::FromUTF8(command));
        root->Add(summary,0,wxEXPAND|wxALL,FromDIP(8));
        auto *tabs = new wxNotebook(this,wxID_ANY);
        stdout_ = new EditorBridge(tabs,[](const SCNotification &) {});
        stderr_ = new EditorBridge(tabs,[](const SCNotification &) {});
        stdout_->SetName("tool_stdout"); stderr_->SetName("tool_stderr");
        for (auto *editor : {stdout_,stderr_}) {
            editor->send(SCI_SETCODEPAGE,SC_CP_UTF8,0);
            editor->send(SCI_SETREADONLY,1,0);
            editor->send(SCI_SETWRAPMODE,SC_WRAP_WORD,0);
            editor->send(SCI_SETMARGINWIDTHN,0,0);
        }
        tabs->AddPage(stdout_,"标准输出"); tabs->AddPage(stderr_,"错误输出");
        root->Add(tabs,1,wxEXPAND|wxLEFT|wxRIGHT,FromDIP(8));
        status_ = new wxStaticText(this,wxID_ANY,"正在启动；输出按 UTF-8 显示，无效字节显示为 \\xNN。");
        status_->SetName("tool_process_status");
        root->Add(status_,0,wxALL,FromDIP(8));
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        auto *saveOut = new wxButton(this,wxID_ANY,"保存标准输出");
        auto *saveError = new wxButton(this,wxID_ANY,"保存错误输出");
        stop_ = new wxButton(this,wxID_ANY,"停止");
        buttons->Add(saveOut,0,wxRIGHT,FromDIP(8)); buttons->Add(saveError,0,wxRIGHT,FromDIP(8)); buttons->AddStretchSpacer(); buttons->Add(stop_);
        root->Add(buttons,0,wxEXPAND|wxALL,FromDIP(8)); SetSizer(root);
        saveOut->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { save(session_.output(),"stdout.txt"); });
        saveError->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { save(session_.errors(),"stderr.txt"); });
        stop_->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { if (!session_.stop()) status_->SetLabel("停止失败，进程仍在运行。"); });
        Bind(wxEVT_TIMER,[this](wxTimerEvent &) {
            session_.poll();
            append(stdout_,session_.output(),outPosition_,session_.finished());
            append(stderr_,session_.errors(),errorPosition_,session_.finished());
            if (session_.finished()) {
                timer_.Stop(); stop_->Disable();
                status_->SetLabel(session_.truncated() ? "输出达到资源限额，工具已停止；已保留限制内的原始字节。" :
                    wxString::Format("进程已%s，退出码 %d。",session_.stopped() ? "停止" : "结束",session_.exitCode()));
            } else status_->SetLabel(wxString::Format("运行中 · 标准输出 %zu 字节 · 错误输出 %zu 字节",session_.output().size(),session_.errors().size()));
        });
        std::string error;
        started_ = session_.start(invocation,error);
        if (started_) timer_.Start(50);
        else { startError_ = error; status_->SetLabel(wxString::FromUTF8(error)); stop_->Disable(); }
        CentreOnParent();
    }
    ~ToolOutputFrame() override { timer_.Stop(); }
    bool started() const { return started_; }
    const std::string &startError() const { return startError_; }
};

class ToolsDialog final : public LanguageDialog {
    DialogLanguage language_;
    ToolSettings settings_;
    ToolContext context_;
    std::function<bool(const ToolSettings &)> persist_;
    std::function<bool()> verify_;
    wxListBox *list_ = nullptr;
    wxTextCtrl *name_ = nullptr, *executable_ = nullptr, *directory_ = nullptr, *arguments_ = nullptr,
        *commandLine_ = nullptr,*folder_ = nullptr;
    wxWindow *outputParent_ = nullptr;
    ResourceLimits limits_;
    void refresh(int selected = -1) {
        list_->Clear();
        for (const auto &tool : settings_.tools) list_->Append(wxString::FromUTF8(tool.name));
        if (selected >= 0 && selected < static_cast<int>(settings_.tools.size())) { list_->SetSelection(selected); select(selected); }
    }
    void select(int index) {
        const auto &tool = settings_.tools.at(static_cast<size_t>(index));
        name_->SetValue(wxString::FromUTF8(tool.name)); executable_->SetValue(wxString::FromUTF8(tool.executable));
        directory_->SetValue(wxString::FromUTF8(tool.directory));
        commandLine_->SetValue(wxString::FromUTF8(tool.commandLine)); folder_->SetValue(wxString::FromUTF8(tool.folder));
        std::string arguments;
        for (size_t i = 0; i < tool.arguments.size(); ++i) { if (i) arguments += '\n'; arguments += tool.arguments[i]; }
        arguments_->SetValue(wxString::FromUTF8(arguments));
    }
    static std::string value(wxTextCtrl *control) {
        const auto string = control->GetValue(); const auto bytes = string.ToUTF8();
        return std::string(bytes.data(),bytes.length());
    }
    bool current(ExternalTool &tool) {
        tool.name = value(name_); tool.executable = value(executable_); tool.directory = value(directory_);
        tool.commandLine = value(commandLine_); tool.folder = value(folder_);
        const auto arguments = value(arguments_);
        if (!arguments.empty()) {
            size_t begin = 0;
            do {
                const auto end = arguments.find('\n',begin);
                tool.arguments.push_back(arguments.substr(begin,end == std::string::npos ? end : end-begin));
                if (end == std::string::npos) break;
                begin = end+1;
            } while (true);
        }
        ToolSettings candidate; candidate.tools.push_back(tool);
        if (!validateToolSettings(candidate,limits_)) {
            showInterfaceMessage(this,"请填写名称，并选择程序路径加参数或原版命令行。配置须在设置的资源预算内。","外部工具",wxOK|wxICON_ERROR); return false;
        }
        return true;
    }
public:
    ToolsDialog(wxWindow *parent,const ToolSettings &settings,const ToolContext &context,
                std::function<bool(const ToolSettings &)> persist,const ResourceLimits &limits = {},
                std::function<bool()> verify = {},const EditorSettings &language = {})
        : LanguageDialog(parent,wxID_ANY,"外部工具",wxDefaultPosition,wxSize(820,590),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),
           settings_(settings),context_(context),persist_(std::move(persist)),verify_(std::move(verify)),
           outputParent_(parent),limits_(limits) {
        language_.title(this,"Run");
        auto *root = new wxBoxSizer(wxVERTICAL), *body = new wxBoxSizer(wxHORIZONTAL);
        list_ = new wxListBox(this,wxID_ANY,wxDefaultPosition,FromDIP(wxSize(180,-1)));
        body->Add(list_,0,wxEXPAND|wxRIGHT,FromDIP(10));
        auto *form = new wxBoxSizer(wxVERTICAL);
        auto field = [&](const wxString &label,wxTextCtrl *&control,long style = 0) {
            auto *caption = new wxStaticText(this,wxID_ANY,label);
            if (&control == &executable_) language_.label(caption,"Run",1903);
            form->Add(caption,0,wxTOP,FromDIP(6));
            control = new wxTextCtrl(this,wxID_ANY,{},wxDefaultPosition,wxDefaultSize,style);
            form->Add(control,style ? 1 : 0,wxEXPAND|wxTOP,FromDIP(3));
        };
        field("名称",name_); field("程序路径（可使用 PATH 中的程序名）",executable_);
        field("工作目录（留空使用应用当前目录）",directory_);
        field("Run 菜单文件夹（留空放在菜单顶层）",folder_);
        field("原版命令行（填写后请清空程序路径和参数，支持 $(...) 与 %环境变量%）",commandLine_);
        field("参数：每行一个，空行表示空参数；无需添加引号",arguments_,wxTE_MULTILINE);
        body->Add(form,1,wxEXPAND); root->Add(body,1,wxEXPAND|wxALL,FromDIP(12));
        auto *help = new wxStaticText(this,wxID_ANY,
            "占位符：{file} {dir} {name} {stem} {workspace} {selection} {line} {column}\n"
            "原版占位符：$(FULL_CURRENT_PATH) $(CURRENT_WORD) $(CURRENT_LINESTR) 等。\n"
            "字面花括号写为 {{ 和 }}。点击运行才启动程序；保存配置不会自动运行。\n"
            "工具可访问当前用户的文件与网络。标准输入关闭；输出上限可在设置中调整。");
        root->Add(help,0,wxLEFT|wxRIGHT|wxBOTTOM,FromDIP(12));
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        auto *fresh = new wxButton(this,wxID_ANY,"新建"), *save = new wxButton(this,wxID_ANY,"保存配置"),
             *remove = new wxButton(this,wxID_ANY,"删除"), *run = new wxButton(this,wxID_ANY,"运行"), *close = new wxButton(this,wxID_CANCEL,"关闭");
        save->SetName("tools_save"); run->SetName("tools_run");
        for (auto *button : {fresh,save,remove}) buttons->Add(button,0,wxRIGHT,FromDIP(8));
        language_.label(save,"Run",1904); language_.label(run,"Run",1); language_.label(close,"Run",2);
        buttons->AddStretchSpacer(); buttons->Add(run,0,wxRIGHT,FromDIP(8)); buttons->Add(close);
        root->Add(buttons,0,wxEXPAND|wxALL,FromDIP(12)); SetSizer(root);
        list_->Bind(wxEVT_LISTBOX,[this](wxCommandEvent &event) { select(event.GetInt()); });
        fresh->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { list_->DeselectAll(); name_->Clear(); executable_->Clear(); directory_->Clear(); arguments_->Clear(); commandLine_->Clear(); folder_->Clear(); });
        save->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            ExternalTool tool; if (!current(tool)) return;
            auto candidate = settings_;
            const int selected = list_->GetSelection();
            if (selected == wxNOT_FOUND) candidate.tools.push_back(tool); else candidate.tools.at(selected) = tool;
            if (!validateToolSettings(candidate,limits_)) { showInterfaceMessage(this,"工具名称重复或配置超过资源预算。","外部工具",wxOK|wxICON_ERROR); return; }
            if (persist_(candidate)) { settings_ = std::move(candidate); refresh(selected == wxNOT_FOUND ? static_cast<int>(settings_.tools.size())-1 : selected); }
        });
        remove->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            const int index = list_->GetSelection(); if (index == wxNOT_FOUND) return;
            auto candidate = settings_; candidate.tools.erase(candidate.tools.begin()+index);
            if (persist_(candidate)) { settings_ = std::move(candidate); refresh(); name_->Clear(); executable_->Clear(); directory_->Clear(); arguments_->Clear(); commandLine_->Clear(); folder_->Clear(); }
        });
        run->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            ExternalTool tool; if (!current(tool)) return;
            if (list_->GetSelection() != wxNOT_FOUND && verify_ && !verify_()) return;
            ToolInvocation invocation; std::string error;
            if (!expandTool(tool,context_,invocation,error,limits_)) { showInterfaceMessage(this,wxString::FromUTF8(error),"外部工具",wxOK|wxICON_ERROR); return; }
            (new ToolOutputFrame(outputParent_,tool,invocation,limits_))->Show();
        });
        refresh(settings_.tools.empty() ? -1 : 0); language_.apply(this,language); CentreOnParent();
    }
};

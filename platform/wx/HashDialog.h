#pragma once
#include "StreamArtifacts.h"
#include "DialogLanguage.h"
#include "NativeMessageDialog.h"
#include <wx/wx.h>
#include <wx/clipbrd.h>
#include <wx/progdlg.h>
#include <wx/choicdlg.h>
#include <wx/filedlg.h>
#include <filesystem>
#include <chrono>
#include <thread>

inline StreamArtifacts::Hash chooseHash(wxWindow *parent,bool &accepted) {
    wxArrayString choices;
    for (auto algorithm : {StreamArtifacts::Hash::Sha256,StreamArtifacts::Hash::Md5,StreamArtifacts::Hash::Sha1,
                           StreamArtifacts::Hash::Sha3,StreamArtifacts::Hash::Crc32,StreamArtifacts::Hash::Sha512})
        choices.Add(StreamArtifacts::hashName(algorithm));
    LanguageWindow<wxSingleChoiceDialog> dialog(parent,"选择哈希算法；文件哈希包含编码、BOM 和二进制字节。","全文文件哈希",choices);
    accepted = dialog.ShowModal() == wxID_OK;
    const StreamArtifacts::Hash algorithms[] = {StreamArtifacts::Hash::Sha256,StreamArtifacts::Hash::Md5,
        StreamArtifacts::Hash::Sha1,StreamArtifacts::Hash::Sha3,StreamArtifacts::Hash::Crc32,StreamArtifacts::Hash::Sha512};
    return accepted ? algorithms[dialog.GetSelection()] : StreamArtifacts::Hash::Sha256;
}
inline void showHash(wxWindow *parent,StreamArtifacts::Hash algorithm,const std::string &source,const std::string &value) {
    LanguageDialog dialog(parent,wxID_ANY,"文件哈希",wxDefaultPosition,wxSize(650,250),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    auto *root = new wxBoxSizer(wxVERTICAL);
    root->Add(new wxStaticText(&dialog,wxID_ANY,wxString::FromUTF8(source)),0,wxALL|wxEXPAND,12);
    root->Add(new wxStaticText(&dialog,wxID_ANY,StreamArtifacts::hashName(algorithm)),0,wxLEFT|wxRIGHT,12);
    root->Add(new wxTextCtrl(&dialog,wxID_ANY,wxString::FromUTF8(value),wxDefaultPosition,wxDefaultSize,
        wxTE_READONLY|wxTE_MULTILINE),1,wxALL|wxEXPAND,12);
    auto *buttons = new wxBoxSizer(wxHORIZONTAL);
    auto *copy = new wxButton(&dialog,wxID_ANY,"复制哈希");
    buttons->Add(copy,0,wxALL,6); buttons->Add(new wxButton(&dialog,wxID_OK,"关闭"),0,wxALL,6);
    copy->Bind(wxEVT_BUTTON,[value](wxCommandEvent &) {
        if (wxTheClipboard->Open()) { wxTheClipboard->SetData(new wxTextDataObject(wxString::FromUTF8(value))); wxTheClipboard->Close(); }
    });
    root->Add(buttons,0,wxALIGN_RIGHT); dialog.SetSizer(root); dialog.CentreOnParent(); dialog.ShowModal();
}
inline bool computeFileHash(wxWindow *parent,const std::string &path,StreamArtifacts::Hash algorithm,
                            std::string &value,std::string &error) {
    DiskDocument::Progress progress;
    std::atomic<bool> done{false};
    wxProgressDialog dialog("磁盘文件哈希","正在读取文件，可取消…",1000,parent,
        wxPD_CAN_ABORT|wxPD_APP_MODAL|wxPD_AUTO_HIDE|wxPD_ELAPSED_TIME);
    bool success = false;
    std::thread worker([&] {
        success = StreamArtifacts::hashFile(path,algorithm,progress,value,error);
        done = true;
    });
    struct Join { std::thread &worker; DiskDocument::Progress &progress; ~Join() { progress.cancel = true; if (worker.joinable()) worker.join(); } } join{worker,progress};
    while (!done.load()) {
        if (!dialog.Pulse(wxString::Format("已读取 %llu 字节，可取消…",static_cast<unsigned long long>(progress.bytes.load()))))
            progress.cancel = true;
        wxYieldIfNeeded();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    worker.join();
    return success;
}
inline bool generateTextHash(const std::string &text,bool perLine,StreamArtifacts::Hash algorithm,
                             const ResourceLimits &limits,std::string &result,std::string &error) {
    if (text.size() > ResourceLimits::mib(limits.toolInputMiB)) { error = "文本超过工具输入资源预算。"; return false; }
    std::string candidate;
    auto add = [&](const std::string &bytes) {
        DiskDocument::Progress progress; std::string digest;
        if (!StreamArtifacts::hash([&](uint64_t p,size_t n,std::string &part,std::string &) {
            part = bytes.substr(p,n); return true;
        },bytes.size(),algorithm,progress,digest,error)) return false;
        candidate += digest; return true;
    };
    if (!text.empty()) {
        if (!perLine) { if (!add(text)) return false; }
        else for (size_t begin = 0;begin < text.size();) {
            const auto lf = text.find('\n',begin);
            size_t end = lf == std::string::npos ? text.size() : lf;
            if (end > begin && text[end-1] == '\r') --end;
            if (end > begin && !add(text.substr(begin,end-begin))) return false;
            candidate += "\r\n";
            if (candidate.size() > ResourceLimits::mib(limits.toolOutputMiB)) {
                error = "结果超过工具输出资源预算。"; return false;
            }
            if (lf == std::string::npos) break;
            begin = lf+1;
        }
    }
    if (candidate.size() > ResourceLimits::mib(limits.toolOutputMiB)) { error = "结果超过工具输出资源预算。"; return false; }
    result = std::move(candidate); error.clear(); return true;
}

inline std::string hashLanguagePath(StreamArtifacts::Hash algorithm,bool files) {
    const auto prefix = algorithm == StreamArtifacts::Hash::Md5 ? "MD5" :
        algorithm == StreamArtifacts::Hash::Sha256 ? "SHA256" : algorithm == StreamArtifacts::Hash::Sha1 ? "SHA1" :
        algorithm == StreamArtifacts::Hash::Sha512 ? "SHA512" : "";
    return *prefix ? std::string(prefix)+(files ? "FromFilesDlg" : "FromTextDlg") : std::string{};
}
class TextHashDialog final : public LanguageDialog {
    DialogLanguage language_;
    StreamArtifacts::Hash algorithm_;
    ResourceLimits limits_;
    wxStaticText *status_;
public:
    wxTextCtrl *input, *output;
    wxCheckBox *perLine;
    StreamArtifacts::Hash algorithm() const { return algorithm_; }
    void ConfigureLanguage(const EditorSettings &settings) { language_.apply(this,settings); }
    void setLimits(const ResourceLimits &limits) { limits_ = limits; update(); }
    void update() {
        std::string result,error;
        if (generateTextHash(std::string(input->GetValue().utf8_string()),perLine->GetValue(),algorithm_,limits_,result,error))
            output->ChangeValue(wxString::FromUTF8(result));
        else output->ChangeValue({});
        status_->SetLabel(wxString::FromUTF8(error));
    }
    TextHashDialog(wxWindow *parent,StreamArtifacts::Hash algorithm,const ResourceLimits &limits,const EditorSettings &settings = {})
        :LanguageDialog(parent,wxID_ANY,wxString::FromUTF8(std::string(StreamArtifacts::hashName(algorithm))+" 文本生成器"),
            wxDefaultPosition,wxSize(700,520),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),algorithm_(algorithm),limits_(limits) {
        const auto path = hashLanguagePath(algorithm,false); language_.title(this,path);
        auto *root = new wxBoxSizer(wxVERTICAL);
        root->Add(new wxStaticText(this,wxID_ANY,"输入要计算的文本"),0,wxALL,10);
        input = new wxTextCtrl(this,wxID_ANY,{},wxDefaultPosition,wxDefaultSize,wxTE_MULTILINE);
        root->Add(input,1,wxLEFT|wxRIGHT|wxEXPAND,10);
        perLine = new wxCheckBox(this,wxID_ANY,"逐行生成"); root->Add(perLine,0,wxALL,10);
        language_.label(perLine,path,1932);
        output = new wxTextCtrl(this,wxID_ANY,{},wxDefaultPosition,wxDefaultSize,wxTE_MULTILINE|wxTE_READONLY);
        root->Add(output,1,wxLEFT|wxRIGHT|wxEXPAND,10);
        status_ = new wxStaticText(this,wxID_ANY,{}); root->Add(status_,0,wxALL|wxEXPAND,10);
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        auto *copy = new wxButton(this,wxID_ANY,"复制结果");
        buttons->Add(copy,0,wxALL,8); buttons->Add(new wxButton(this,wxID_CANCEL,"关闭"),0,wxALL,8);
        language_.label(copy,path,1934); language_.label(FindWindow(wxID_CANCEL),path,2);
        root->Add(buttons,0,wxALIGN_RIGHT);
        input->Bind(wxEVT_TEXT,[this](wxCommandEvent &) { update(); });
        perLine->Bind(wxEVT_CHECKBOX,[this](wxCommandEvent &) { update(); });
        copy->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            if (wxTheClipboard->Open()) {
                wxTheClipboard->SetData(new wxTextDataObject(output->GetValue())); wxTheClipboard->Close();
            }
        });
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { Hide(); },wxID_CANCEL);
        Bind(wxEVT_CLOSE_WINDOW,[this](wxCloseEvent &) { Hide(); });
        SetSizer(root); ConfigureLanguage(settings); CentreOnParent();
    }
};
inline TextHashDialog *showTextHashGenerator(wxWindow *parent,StreamArtifacts::Hash algorithm,const ResourceLimits &limits,
    const EditorSettings &settings = {}) {
    TextHashDialog *dialog = nullptr;
    for (auto *child : parent->GetChildren())
        if (auto *existing = dynamic_cast<TextHashDialog *>(child);existing && existing->algorithm() == algorithm) {
            dialog = existing; break;
        }
    if (!dialog) dialog = new TextHashDialog(parent,algorithm,limits,settings);
    dialog->ConfigureLanguage(settings); dialog->setLimits(limits); dialog->Show(); dialog->Raise(); dialog->input->SetFocus(); return dialog;
}

class FileHashDialog final : public LanguageDialog {
    StreamArtifacts::Hash algorithm_;
    DialogLanguage language_;
public:
    wxTextCtrl *paths, *output;
    StreamArtifacts::Hash algorithm() const { return algorithm_; }
    void ConfigureLanguage(const EditorSettings &settings) { language_.apply(this,settings); }
    bool loadFiles(const wxArrayString &files,std::string &error) {
        std::string names,result;
        for (const auto &file : files) {
            const std::string path(file.utf8_string()); std::string value;
            if (!computeFileHash(this,path,algorithm_,value,error)) return false;
            names += path+"\r\n";
            result += value+"  "+std::filesystem::u8path(path).filename().u8string()+"\r\n";
        }
        paths->ChangeValue(wxString::FromUTF8(names)); output->ChangeValue(wxString::FromUTF8(result)); return true;
    }
    FileHashDialog(wxWindow *parent,StreamArtifacts::Hash algorithm,const EditorSettings &settings = {})
        :LanguageDialog(parent,wxID_ANY,wxString::FromUTF8(std::string(StreamArtifacts::hashName(algorithm))+" 文件哈希"),
            wxDefaultPosition,wxSize(700,520),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),algorithm_(algorithm) {
        const auto path = hashLanguagePath(algorithm,true); language_.title(this,path);
        auto *root = new wxBoxSizer(wxVERTICAL);
        root->Add(new wxStaticText(this,wxID_ANY,"文件路径"),0,wxALL,10);
        paths = new wxTextCtrl(this,wxID_ANY,{},wxDefaultPosition,wxDefaultSize,wxTE_MULTILINE|wxTE_READONLY);
        root->Add(paths,1,wxLEFT|wxRIGHT|wxEXPAND,10);
        root->Add(new wxStaticText(this,wxID_ANY,"哈希与文件名"),0,wxALL,10);
        output = new wxTextCtrl(this,wxID_ANY,{},wxDefaultPosition,wxDefaultSize,wxTE_MULTILINE|wxTE_READONLY);
        root->Add(output,1,wxLEFT|wxRIGHT|wxEXPAND,10);
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        auto *select = new wxButton(this,wxID_ANY,"选择文件...");
        auto *copy = new wxButton(this,wxID_ANY,"复制结果");
        buttons->Add(select,0,wxALL,8); buttons->Add(copy,0,wxALL,8);
        buttons->Add(new wxButton(this,wxID_CANCEL,"关闭"),0,wxALL,8); root->Add(buttons,0,wxALIGN_RIGHT);
        language_.label(select,path,1922); language_.label(copy,path,1924); language_.label(FindWindow(wxID_CANCEL),path,2);
        select->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            wxFileDialog dialog(this,"选择要计算哈希的文件",{},{},"所有文件|*",wxFD_OPEN|wxFD_FILE_MUST_EXIST|wxFD_MULTIPLE);
            if (dialog.ShowModal() != wxID_OK) return;
            wxArrayString files; dialog.GetPaths(files); std::string error;
            if (!loadFiles(files,error)) showInterfaceMessage(this,wxString::FromUTF8(error),"文件哈希",wxOK|wxICON_ERROR);
        });
        copy->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            if (wxTheClipboard->Open()) { wxTheClipboard->SetData(new wxTextDataObject(output->GetValue())); wxTheClipboard->Close(); }
        });
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { Hide(); },wxID_CANCEL);
        Bind(wxEVT_CLOSE_WINDOW,[this](wxCloseEvent &) { Hide(); }); SetSizer(root); ConfigureLanguage(settings); CentreOnParent();
    }
};
inline FileHashDialog *showFileHashDialog(wxWindow *parent,StreamArtifacts::Hash algorithm,const EditorSettings &settings = {}) {
    FileHashDialog *dialog = nullptr;
    for (auto *child : parent->GetChildren())
        if (auto *existing = dynamic_cast<FileHashDialog *>(child);existing && existing->algorithm() == algorithm) {
            dialog = existing; break;
        }
    if (!dialog) dialog = new FileHashDialog(parent,algorithm,settings);
    dialog->ConfigureLanguage(settings); dialog->Show(); dialog->Raise(); return dialog;
}

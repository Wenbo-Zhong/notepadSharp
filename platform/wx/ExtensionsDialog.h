#pragma once
#include "App.h"
#include "EditorBridge.h"
#include "ILexer.h"
#include "AtomicFile.h"
#include "UdlRulesDialog.h"
#include "NativeMessageDialog.h"
#include <wx/wx.h>
#include <wx/filedlg.h>
#include <wx/scrolwin.h>
#include <wx/wrapsizer.h>
#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <algorithm>
#include <sstream>

namespace ExtensionUI {
inline std::string value(const wxString &s) { const auto b = s.ToUTF8(); return b.data() ? std::string(b.data(),b.length()) : std::string(); }
inline void error(wxWindow *parent,const std::string &s) { showInterfaceMessage(parent,wxString::FromUTF8(s),"扩展",wxOK|wxICON_ERROR); }
}
class CustomLanguagesPanel final : public LanguagePanel {
    App &app_;
    DialogLanguage language_;
    std::vector<CustomLanguage> languages_;
    wxListBox *list_;
    std::array<wxTextCtrl *,19> fields_{};
    wxCheckBox *ignoreCase_,*darkTheme_;
    EditorBridge *preview_;
    wxStaticText *status_;
    wxTimer editTimer_;
    int selected_ = 0;
    bool loading_ = false,dirty_ = false;
    uint64_t revision_ = 0;
    std::string librarySnapshot_,templateSnapshot_;
    std::string snapshot(const std::vector<CustomLanguage> &languages) const {
        std::ostringstream out; writeCustomLanguages(out,languages,app_.settings().resources); return out.str();
    }
    void message(const wxString &text) { status_->SetLabel(text); Layout(); }
    void fileResult(bool udl,bool importing,bool success,const std::string &detail = {}) {
        if (!success && !detail.empty()) message(wxString::FromUTF8(detail));
        if (udl) {
            const auto key = importing ? (success ? "UDL_importSuccessful" : "UDL_importFails") :
                (success ? "UDL_exportSuccessful" : "UDL_exportFails");
            showNativeMessage(this,nativeMessage(app_.settings(),key,"自定义语言",
                importing ? (success ? "导入成功。" : "导入失败。") : (success ? "导出成功。" : "导出失败。")),
                wxOK|(success ? wxICON_INFORMATION : wxICON_WARNING));
        } else if (!success) ExtensionUI::error(this,detail.empty() ? "语言库操作失败。" : detail);
    }
    bool publish(const std::vector<CustomLanguage> &candidate,
            const std::string &previousName = {},const std::string &newName = {}) {
        if (revision_ != app_.customLanguageRevision()) {
            message("语言库已在其它入口改变；当前输入已保留。请先撤销未生效修改，再重新编辑。"); return false;
        }
        if (!validateCustomLanguages({candidate.front()},app_.settings().resources) ||
            !validateCustomLanguages(stored(candidate),app_.settings().resources)) {
            message("尚未生效：请检查名称、扩展名、配对分隔符、24 个色值及语言库资源预算。"); return false;
        }
        const auto library = snapshot(stored(candidate)),temporary = snapshot({candidate.front()});
        if (library != librarySnapshot_ && !app_.setCustomLanguages(stored(candidate),previousName,newName)) {
            message("保存失败，输入已保留。请检查语言目录后重试。"); return false;
        }
        // The ephemeral template was validated above and has no file publication.
        if (temporary != templateSnapshot_ && !app_.setCustomLanguageTemplate(candidate.front())) {
            message("临时模板未生效，输入已保留。"); return false;
        }
        languages_ = app_.customLanguages(); languages_.insert(languages_.begin(),app_.customLanguageTemplate());
        revision_ = app_.customLanguageRevision();
        librarySnapshot_ = snapshot(stored(languages_)); templateSnapshot_ = snapshot({languages_.front()});
        dirty_ = false; message("修改已自动应用；关闭面板后仍可继续编辑文档。"); return true;
    }
    CustomLanguage language() const {
        CustomLanguage l = languages_.at(static_cast<size_t>(selected_));
        std::array<std::string *,9> strings{{&l.name,&l.extensions,&l.keywords,&l.keywords2,&l.operators,&l.lineComment,&l.blockOpen,&l.blockClose,&l.quotes}};
        for (size_t i = 0; i < strings.size(); ++i) *strings[i] = ExtensionUI::value(fields_[i]->GetValue());
        l.literalExtensions = true;
        l.foldOpen = ExtensionUI::value(fields_[10]->GetValue());
        l.foldMiddle = ExtensionUI::value(fields_[11]->GetValue());
        l.foldClose = ExtensionUI::value(fields_[12]->GetValue());
        for (size_t i = 0; i < l.extraKeywords.size(); ++i) l.extraKeywords[i] = ExtensionUI::value(fields_[13+i]->GetValue());
        l.ignoreCase = ignoreCase_->GetValue();
        l.darkModeTheme = darkTheme_->GetValue();
        std::istringstream in(ExtensionUI::value(fields_[9]->GetValue()));
        for (size_t i = 0; i < l.styleCount; ++i) {
            auto &colour = l.colours[i]; const auto previous = colour;
            std::string token;
            if (!(in >> token)) { l.name.clear(); break; }
            if (token == "-") colour = -1;
            else {
                // UI accepts RGB; Scintilla uses BGR.
                unsigned int rgb = 0; std::istringstream number(token); number >> std::hex >> rgb; number >> std::ws;
                if (token.size() != 6 || !number.eof() || rgb > 0xFFFFFF) { l.name.clear(); break; }
                colour = ((rgb&255)<<16)|(rgb&0xFF00)|((rgb>>16)&255);
            }
            if (colour != previous) {
                l.stylePresent[i] = true;
                l.colorStyle[i] = colour < 0 ? l.colorStyle[i]&~1 : l.colorStyle[i]|1;
            }
        }
        in >> std::ws; if (!in.eof()) l.name.clear();
        return l;
    }
    void select(int index) {
        loading_ = true; selected_ = index;
        const auto &l = languages_.at(static_cast<size_t>(index));
        std::array<const std::string *,9> strings{{&l.name,&l.extensions,&l.keywords,&l.keywords2,&l.operators,&l.lineComment,&l.blockOpen,&l.blockClose,&l.quotes}};
        for (size_t i = 0; i < strings.size(); ++i) fields_[i]->SetValue(wxString::FromUTF8(*strings[i]));
        fields_[1]->SetValue(wxString::FromUTF8(customLanguageExtensions(l)));
        fields_[0]->Enable(index != 0); fields_[1]->Enable(index != 0);
        fields_[10]->SetValue(wxString::FromUTF8(l.foldOpen)); fields_[11]->SetValue(wxString::FromUTF8(l.foldMiddle));
        fields_[12]->SetValue(wxString::FromUTF8(l.foldClose));
        for (size_t i = 0; i < l.extraKeywords.size(); ++i) fields_[13+i]->SetValue(wxString::FromUTF8(l.extraKeywords[i]));
        ignoreCase_->SetValue(l.ignoreCase);
        darkTheme_->SetValue(l.darkModeTheme);
        std::ostringstream out;
        for (auto c : l.colours) {
            if (c == -1) out << "- "; else out << std::hex << std::setw(6) << std::setfill('0') << (((c&255)<<16)|(c&0xFF00)|((c>>16)&255)) << ' ';
        }
        fields_[9]->SetValue(wxString::FromUTF8(out.str())); render(l);
        loading_ = false;
    }
    void render(const CustomLanguage &l) {
        preview_->send(SCI_SETILEXER,0,reinterpret_cast<intptr_t>(createCustomLexer(l)));
        SyntaxConfiguration configuration; configuration.lexer = "notepadsharp_custom";
        configuration.custom = std::make_shared<CustomLanguage>(l);
        app_.themeSyntaxEditor([this](unsigned m,uintptr_t w,intptr_t p) { return preview_->send(m,w,p); },configuration);
        preview_->send(SCI_SETPROPERTY,reinterpret_cast<uintptr_t>("fold"),reinterpret_cast<intptr_t>("1"));
        preview_->send(SCI_SETMARGINTYPEN,2,SC_MARGIN_SYMBOL); preview_->send(SCI_SETMARGINMASKN,2,SC_MASK_FOLDERS);
        preview_->send(SCI_SETMARGINWIDTHN,2,20);
        preview_->send(SCI_COLOURISE,0,-1);
    }
    void refresh(int index = -1) {
        list_->Clear();
        for (size_t i = 0;i < languages_.size();++i)
            list_->Append(i == 0 ? "User Defined（临时模板）" : wxString::FromUTF8(languages_[i].name));
        if (index >= 0) { list_->SetSelection(index); select(index); }
    }
    static std::vector<CustomLanguage> stored(const std::vector<CustomLanguage> &languages) {
        return {languages.begin()+1,languages.end()};
    }
    bool update() {
        editTimer_.Stop();
        if (!dirty_) { synchronize(); return true; }
        auto candidate = languages_; auto l = language();
        if (selected_ > 0 && l.name != languages_[selected_].name &&
            std::any_of(languages_.begin()+1,languages_.end(),[&](const auto &existing) { return existing.name==l.name; })) {
            showNativeMessage(this,nativeMessage(app_.settings(),"UDLNewNameError","自定义语言错误",
                "此名称已被其它语言使用，请输入另一个名称。"),wxOK|wxICON_ERROR);
            return false;
        }
        const auto previousName = selected_ > 0 && l.name != languages_[selected_].name ?
            languages_[selected_].name : std::string{};
        candidate.at(static_cast<size_t>(selected_)) = l;
        if (!publish(candidate,previousName,previousName.empty() ? std::string{} : l.name)) return false;
        if (selected_ > 0) list_->SetString(selected_,wxString::FromUTF8(l.name));
        render(l); return true;
    }
public:
    void ConfigureLanguage(const EditorSettings &settings) {
        language_.apply(this,settings);
    }
    bool flush() { return update(); }
    bool hasDraft() const { return dirty_; }
    void synchronize(bool discardDraft = false) {
        if (dirty_ && !discardDraft) return;
        if (!discardDraft && revision_ == app_.customLanguageRevision()) return;
        editTimer_.Stop(); dirty_ = false;
        const auto previous = languages_.empty() || selected_ == 0 ? CustomLanguage{} : languages_[selected_];
        size_t occurrence=0;
        for (int i=1;i<selected_;++i)
            if (languages_[i].name==previous.name && languages_[i].sourceFile==previous.sourceFile) ++occurrence;
        languages_ = app_.customLanguages(); languages_.insert(languages_.begin(),app_.customLanguageTemplate());
        revision_ = app_.customLanguageRevision();
        librarySnapshot_ = snapshot(stored(languages_)); templateSnapshot_ = snapshot({languages_.front()});
        int index = 0;
        for (size_t i = 1;i < languages_.size();++i) {
            if (languages_[i].name!=previous.name || languages_[i].sourceFile!=previous.sourceFile) continue;
            if (occurrence) { --occurrence; continue; }
            index=static_cast<int>(i); break;
        }
        refresh(index); message("有效修改会自动应用到预览和打开的文档。");
    }
    CustomLanguagesPanel(wxWindow *parent,App &app,std::function<void()> close = {},std::function<void()> dock = {})
        : LanguagePanel(parent,wxID_ANY),app_(app),languages_(app.customLanguages()),editTimer_(this) {
        SetName("custom_languages_panel");
        languages_.insert(languages_.begin(),app.customLanguageTemplate());
        auto *root = new wxBoxSizer(wxVERTICAL), *body = new wxBoxSizer(wxHORIZONTAL), *form = new wxBoxSizer(wxVERTICAL);
        status_ = new wxStaticText(this,wxID_ANY,{});
        root->Add(status_,0,wxEXPAND|wxALL,FromDIP(8));
        auto *formPanel = new wxScrolledWindow(this,wxID_ANY);
        formPanel->SetScrollRate(0,FromDIP(12));
        list_ = new wxListBox(this,wxID_ANY,wxDefaultPosition,FromDIP(wxSize(170,-1))); body->Add(list_,0,wxEXPAND|wxALL,FromDIP(8));
        const char *labels[] = {"名称","扩展名 / 完整文件名（foo bar CMakeLists.txt）","关键字","第二组关键字","运算符字符","行注释","块注释起始","块注释结束","引号字符","24 个 RGB 色值（- 为主题色）：基础 7 项、关键字 3–8、分隔符 2–8、行注释、三组折叠",
            "折叠起始（{ begin）","折叠中间（else）","折叠结束（} end）","第三组关键字","第四组关键字","第五组关键字","第六组关键字","第七组关键字","第八组关键字"};
        for (size_t i = 0; i < fields_.size(); ++i) {
            auto *caption = new wxStaticText(formPanel,wxID_ANY,wxString::FromUTF8(labels[i]));
            caption->SetName(wxString::Format("udl_label_%zu",i));
            form->Add(caption,0,wxTOP,FromDIP(3));
            const int keywordIds[] = {22101,22201,22301,22401,22451,22501,22551,22601};
            if (i == 0) language_.label(caption,"UserDefine",20007);
            else if (i == 1) language_.label(caption,"UserDefine",20009);
            else if (i == 2 || i == 3) language_.label(caption,"UserDefine/Keywords",keywordIds[i-2]);
            else if (i >= 13) language_.label(caption,"UserDefine/Keywords",keywordIds[i-11]);
            else if (i >= 10 && i <= 12) language_.label(caption,"UserDefine/Folder",21224+int(i-10));
            fields_[i] = new wxTextCtrl(formPanel,wxID_ANY); fields_[i]->SetName(wxString::Format("udl_field_%zu",i)); form->Add(fields_[i],0,wxEXPAND);
        }
        ignoreCase_ = new wxCheckBox(formPanel,wxID_ANY,"关键字忽略 ASCII 大小写"); form->Add(ignoreCase_,0,wxTOP,FromDIP(5));
        ignoreCase_->SetName("udl_ignore_case"); language_.label(ignoreCase_,"UserDefine",20012);
        darkTheme_ = new wxCheckBox(formPanel,wxID_ANY,"深色主题语言（相同扩展名时优先用于深色主题）");
        form->Add(darkTheme_,0,wxTOP,FromDIP(5));
        auto *advanced = new wxButton(formPanel,wxID_ANY,"高级规则 / 样式与嵌套");
        advanced->SetName("udl_advanced"); language_.attribute(advanced,"UserDefine/StylerDialog","title");
        form->Add(advanced,0,wxTOP,FromDIP(5));
        advanced->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            if (!update()) return;
            const int selected = selected_;
            UdlRulesDialog dialog(this,languages_[selected],app_.settings());
            if (dialog.ShowModal() == wxID_OK) {
                auto candidate = languages_; candidate[selected] = dialog.language();
                // Preserve advanced edits too when publication fails.
                languages_[selected] = candidate[selected]; select(selected); dirty_ = true;
                if (publish(candidate)) select(selected);
            }
        });
        preview_ = new EditorBridge(formPanel,[](const SCNotification &) {});
        preview_->SetMinSize(FromDIP(wxSize(-1,200)));
        preview_->send(SCI_SETCODEPAGE,SC_CP_UTF8,0);
        preview_->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>("if ready {\n  result = \"文字\" + 123; // comment\n  /* block\n     comment */\n}\n"));
        form->Add(preview_,0,wxEXPAND|wxTOP,FromDIP(8)); formPanel->SetSizer(form); formPanel->FitInside();
        body->Add(formPanel,1,wxEXPAND|wxALL,FromDIP(8)); root->Add(body,1,wxEXPAND);
        auto *buttons = new wxWrapSizer(wxHORIZONTAL);
        for (const auto &name : {"新建","立即应用","撤销未生效修改","删除","导入","导出","导入 UDL XML","导出 UDL XML","重新载入目录"}) {
            auto *b = new wxButton(this,wxID_ANY,wxString::FromUTF8(name)); buttons->Add(b,0,wxRIGHT,FromDIP(6));
            b->SetName(wxString::FromUTF8(std::string("udl_action_")+name));
            const std::string action(name);
            if (action == "新建") language_.label(b,"UserDefine",20003);
            else if (action == "删除") language_.label(b,"UserDefine",20004);
            else if (action == "导入 UDL XML") language_.label(b,"UserDefine",20015);
            else if (action == "导出 UDL XML") language_.label(b,"UserDefine",20016);
            b->Bind(wxEVT_BUTTON,[this,name](wxCommandEvent &) {
                const std::string action(name);
                if (action == "新建") {
                    if (!update()) return;
                    auto language = languages_.front(); language.sourceFile.clear();
                    size_t suffix = languages_.size();
                    do { language.name = "新语言 "+std::to_string(suffix++); }
                    while (std::any_of(languages_.begin()+1,languages_.end(),[&](const auto &l) { return l.name == language.name; }));
                    auto candidate = languages_; candidate.push_back(std::move(language));
                    if (publish(candidate)) refresh(static_cast<int>(languages_.size()-1));
                }
                else if (action == "立即应用") update();
                else if (action == "撤销未生效修改") synchronize(true);
                else if (action == "删除") {
                    if (!update()) return;
                    if (selected_ > 0) {
                        if (showNativeMessage(this,nativeMessage(app_.settings(),"UDLRemoveCurrentLang",
                            "删除当前语言","确定删除当前语言吗？"),wxYES_NO) != wxID_YES) return;
                        const auto previous = selected_-1;
                        const auto removedName = languages_[selected_].name;
                        auto candidate = languages_; candidate.erase(candidate.begin()+selected_);
                        if (publish(candidate,removedName,customLanguageTemplateKey)) refresh(previous);
                    }
                }
                else if (action == "重新载入目录") {
                    if (showInterfaceMessage(this,"丢弃此窗口尚未保存的语言修改，并重新读取配置目录？","重新载入语言",wxYES_NO|wxNO_DEFAULT) != wxID_YES) return;
                    std::string error;
                    if (!app_.reloadCustomLanguages(error)) { ExtensionUI::error(this,error); return; }
                    synchronize(true);
                }
                else {
                    if (!update()) return;
                    const bool udl = action.find("UDL") != std::string::npos;
                    const bool importing = action == "导入" || action == "导入 UDL XML";
                    if (udl && !importing && selected_ == 0) {
                        showNativeMessage(this,nativeMessage(app_.settings(),"UDL_saveBeforeImport","自定义语言",
                            "导出前，请点击“新建”将临时模板保存为命名语言。"));
                        return;
                    }
                    LanguageWindow<wxFileDialog> d(this,importing ? "导入语言库" : "导出语言库",{},udl ? "languages.xml" : "languages.nsu",
                        udl ? "Notepad++ UDL XML|*.xml" : "NotepadSharp 语言库|*.nsu",importing ? wxFD_OPEN|wxFD_FILE_MUST_EXIST : wxFD_SAVE|wxFD_OVERWRITE_PROMPT);
                    d.SetLayoutDirection(GetLayoutDirection());
                    if (d.ShowModal() != wxID_OK) return;
                    std::string error;
                    if (importing) {
                        std::vector<CustomLanguage> imported;
                        if (udl ? importUdlXml(ExtensionUI::value(d.GetPath()),imported,error,app_.settings().resources) : loadCustomLanguages(ExtensionUI::value(d.GetPath()),imported,app_.settings().resources)) {
                            if (udl && imported.empty()) {
                                fileResult(true,true,false,"文件中没有可导入的语言定义。"); return;
                            }
                            auto merged = languages_;
                            for (auto &language : imported) { language.sourceFile.clear(); merged.push_back(std::move(language)); }
                            if (!validateCustomLanguages(stored(merged),app_.settings().resources)) {
                                fileResult(udl,true,false,"导入语言配置无效或超过语言库资源预算。"); return;
                            }
                            const auto selection = selected_;
                            const auto success = publish(merged);
                            if (success) refresh(selection);
                            fileResult(udl,true,success);
                        } else fileResult(udl,true,false,error.empty() ? "语言库无效。" : error);
                    } else {
                        const auto success = udl ? exportUdlXml(ExtensionUI::value(d.GetPath()),{languages_[selected_]},error,app_.settings().resources) :
                            saveCustomLanguages(ExtensionUI::value(d.GetPath()),stored(languages_),app_.settings().resources);
                        fileResult(udl,false,success,error.empty() && !success ? "语言库导出失败。" : error);
                    }
                }
            });
        }
        if (dock) {
            auto *button = new wxButton(this,wxID_ANY,"停靠 / 浮动");
            buttons->Add(button,0,wxRIGHT,FromDIP(6));
            button->Bind(wxEVT_BUTTON,[dock](wxCommandEvent &) { dock(); });
        }
        auto *closeButton = new wxButton(this,wxID_CLOSE,"关闭");
        buttons->Add(closeButton,0,wxRIGHT,FromDIP(6));
        closeButton->Bind(wxEVT_BUTTON,[this,close](wxCommandEvent &) { if (flush()) { if (close) close(); else Hide(); } });
        root->Add(buttons,0,wxALL,FromDIP(8)); SetSizer(root);
        list_->Bind(wxEVT_LISTBOX,[this](wxCommandEvent &e) {
            if (!dirty_ && revision_ != app_.customLanguageRevision()) { synchronize(); return; }
            const int next = e.GetSelection();
            if (!update()) { list_->SetSelection(selected_); return; }
            list_->SetSelection(next); select(next);
        });
        const auto changed = [this](wxCommandEvent &) {
            if (loading_) return;
            dirty_ = true; message("正在编辑…"); editTimer_.StartOnce(250);
        };
        for (auto *field : fields_) field->Bind(wxEVT_TEXT,changed);
        ignoreCase_->Bind(wxEVT_CHECKBOX,changed); darkTheme_->Bind(wxEVT_CHECKBOX,changed);
        Bind(wxEVT_TIMER,[this](wxTimerEvent &) { update(); },editTimer_.GetId());
        synchronize(true);
        ConfigureLanguage(app_.settings());
    }
};

class ScriptPluginsDialog final : public LanguageDialog {
    App &app_;
    std::vector<ScriptPlugin> plugins_;
    wxListBox *list_;
    wxTextCtrl *name_,*output_;
    EditorBridge *source_;
    std::string source() const {
        const auto length = source_->send(SCI_GETLENGTH,0,0);
        std::string s(static_cast<size_t>(length)+1,'\0'); source_->send(SCI_GETTEXT,s.size(),reinterpret_cast<intptr_t>(s.data())); s.resize(static_cast<size_t>(length)); return s;
    }
    void refresh(int index = -1) {
        list_->Clear(); for (const auto &p : plugins_) list_->Append(wxString::FromUTF8(p.name));
        if (index >= 0) {
            list_->SetSelection(index); name_->SetValue(wxString::FromUTF8(plugins_[index].name));
            source_->send(SCI_CLEARALL,0,0); source_->send(SCI_ADDTEXT,plugins_[index].source.size(),reinterpret_cast<intptr_t>(plugins_[index].source.data()));
        }
    }
    bool update() {
        auto next = plugins_; ScriptPlugin plugin{ExtensionUI::value(name_->GetValue()),source()};
        const int selected = list_->GetSelection();
        if (selected < 0) next.push_back(plugin); else next.at(static_cast<size_t>(selected)) = plugin;
        if (!validateScriptPlugins(next)) { ExtensionUI::error(this,"插件名称须唯一；每个源码最多 1 MiB，插件库最多 8 MiB。"); return false; }
        const auto index = static_cast<int>(std::find_if(next.begin(),next.end(),[&](const ScriptPlugin &p) { return p.name == plugin.name; })-next.begin());
        plugins_ = std::move(next); refresh(index); return true;
    }
public:
    ScriptPluginsDialog(wxWindow *parent,App &app) : LanguageDialog(parent,wxID_ANY,"Lua 脚本插件",wxDefaultPosition,wxSize(950,700),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),app_(app),plugins_(app.scriptPlugins()) {
        auto *root = new wxBoxSizer(wxVERTICAL), *body = new wxBoxSizer(wxHORIZONTAL), *form = new wxBoxSizer(wxVERTICAL);
        root->Add(new wxStaticText(this,wxID_ANY,"API v1：editor.text / selection / replace / set_text / path / log；UTF-8 字节偏移从 0 开始。\n点击运行才执行；一次撤销；不提供文件、网络、进程、动态加载或 Lua 模式匹配接口。"),0,wxALL,FromDIP(8));
        list_ = new wxListBox(this,wxID_ANY,wxDefaultPosition,FromDIP(wxSize(170,-1))); body->Add(list_,0,wxEXPAND|wxALL,FromDIP(8));
        name_ = new wxTextCtrl(this,wxID_ANY); form->Add(name_,0,wxEXPAND);
        source_ = new EditorBridge(this,[](const SCNotification &) {}); source_->send(SCI_SETCODEPAGE,SC_CP_UTF8,0); form->Add(source_,1,wxEXPAND|wxTOP,FromDIP(8));
        output_ = new wxTextCtrl(this,wxID_ANY,{},wxDefaultPosition,FromDIP(wxSize(-1,100)),wxTE_MULTILINE|wxTE_READONLY); form->Add(output_,0,wxEXPAND|wxTOP,FromDIP(8));
        body->Add(form,1,wxEXPAND|wxALL,FromDIP(8)); root->Add(body,1,wxEXPAND);
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        for (const auto &name : {"新建","更新条目","删除","导入 .lua","导出 .lua","运行"}) {
            auto *b = new wxButton(this,wxID_ANY,wxString::FromUTF8(name)); buttons->Add(b,0,wxRIGHT,FromDIP(6));
            b->Bind(wxEVT_BUTTON,[this,name](wxCommandEvent &) {
                const std::string action(name);
                if (action == "运行") { std::string out,error; if (!app_.runPlugin(source(),out,error)) out += "\n"+error; output_->SetValue(wxString::FromUTF8(out)); }
                else if (action == "更新条目") update();
                else if (action == "删除") { const int i = list_->GetSelection(); if (i >= 0) { plugins_.erase(plugins_.begin()+i); refresh(); name_->Clear(); source_->send(SCI_CLEARALL,0,0); } }
                else if (action == "新建") { list_->SetSelection(wxNOT_FOUND); name_->SetValue("新插件"); source_->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>("return {api_version=1, run=function()\n  local s,a,b = editor.selection()\n  editor.replace(a,b,string.upper(s))\n  editor.log(\"完成\")\nend}\n")); }
                else {
                    const bool importing = action == "导入 .lua";
                    wxFileDialog d(this,importing ? "导入源码" : "导出源码",{},"plugin.lua","Lua 源码|*.lua",importing ? wxFD_OPEN|wxFD_FILE_MUST_EXIST : wxFD_SAVE|wxFD_OVERWRITE_PROMPT);
                    if (d.ShowModal() != wxID_OK) return;
                    const auto p = ExtensionUI::value(d.GetPath());
                    if (importing) {
                        std::error_code ec; const auto size = std::filesystem::file_size(std::filesystem::u8path(p),ec);
                        if (ec || size > 1024*1024) { ExtensionUI::error(this,"源码读取失败或超过 1 MiB。"); return; }
                        std::ifstream in(std::filesystem::u8path(p),std::ios::binary); std::string s(std::istreambuf_iterator<char>(in),{});
                        if (!in || !validateScriptPlugins({{"导入",s}})) { ExtensionUI::error(this,"源码不是有效 UTF-8。"); return; }
                        name_->SetValue(wxString::FromUTF8(std::filesystem::u8path(p).stem().u8string()));
                        list_->SetSelection(wxNOT_FOUND);
                        source_->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(s.c_str()));
                    } else { std::string error; if (!writeFileAtomic(p,source(),error)) ExtensionUI::error(this,error); }
                }
            });
        }
        root->Add(buttons,0,wxALL,FromDIP(8)); root->Add(CreateButtonSizer(wxOK|wxCANCEL),0,wxEXPAND|wxALL,FromDIP(8)); SetSizer(root);
        list_->Bind(wxEVT_LISTBOX,[this](wxCommandEvent &e) { refresh(e.GetSelection()); });
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            if ((!name_->GetValue().empty() && !update()) || !app_.setScriptPlugins(plugins_)) { ExtensionUI::error(this,"插件库保存失败。"); return; }
            EndModal(wxID_OK);
        },wxID_OK);
        refresh(plugins_.empty() ? -1 : 0); CentreOnParent();
    }
};

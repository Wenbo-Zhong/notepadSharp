#pragma once
#include "CustomLanguages.h"
#include "DialogLanguage.h"
#include "NativeMessageDialog.h"
#include <wx/wx.h>
#include <wx/notebook.h>
#include <wx/scrolwin.h>
#include <wx/checklst.h>
#include <wx/spinctrl.h>
#include <iomanip>
#include <sstream>

namespace UdlUI {
inline std::string text(const wxString &s) { const auto b = s.ToUTF8(); return b.data() ? std::string(b.data(),b.length()) : std::string(); }
inline wxString rgb(int c) {
    if (c < 0) return "-";
    std::ostringstream out; out << std::hex << std::setw(6) << std::setfill('0') << (((c&255)<<16)|(c&0xff00)|((c>>16)&255));
    return wxString::FromUTF8(out.str());
}
inline bool colour(const wxString &s,int &c) {
    const auto t = text(s);
    if (t == "-") { c = -1; return true; }
    unsigned int n; std::istringstream in(t); in >> std::hex >> n;
    if (!in || t.size() != 6 || n > 0xffffff) return false;
    in >> std::ws; if (!in.eof()) return false;
    c = ((n&255)<<16)|(n&0xff00)|((n>>16)&255); return true;
}
inline const char *styleNames[] = {"默认","块注释","关键字 1","关键字 2","分隔符 1","数字","运算符",
    "关键字 3","关键字 4","关键字 5","关键字 6","关键字 7","关键字 8",
    "分隔符 2","分隔符 3","分隔符 4","分隔符 5","分隔符 6","分隔符 7","分隔符 8",
    "行注释","代码折叠 1","代码折叠 2","注释内折叠"};
inline wxString styleName(size_t index,const EditorSettings &settings) {
    const char *paths[] = {"Folder","Comment","Keywords","Keywords","Operator","Comment","Operator",
        "Keywords","Keywords","Keywords","Keywords","Keywords","Keywords",
        "Operator","Operator","Operator","Operator","Operator","Operator","Operator","Comment","Folder","Folder","Folder"};
    const int ids[] = {21101,23101,22101,22201,24201,23201,24101,22301,22401,22451,22501,22551,22601,
        24301,24401,24451,24501,24551,24601,24651,23301,21220,21320,21420};
    return wxString::FromUTF8(dialogItem(settings,std::string("UserDefine/")+paths[index],ids[index],styleNames[index]));
}
}
class UdlRulesDialog final : public LanguageDialog {
    CustomLanguage candidate_;
    DialogLanguage language_;
    std::vector<std::pair<wxTextCtrl *,std::string *>> fields_;
    std::array<wxCheckBox *,8> prefixes_{};
    wxCheckBox *foldComments_,*compact_,*separate_,*bold_,*italic_,*underline_,*foregroundEnabled_,*backgroundEnabled_,*inheritFontStyle_;
    wxChoice *pure_,*decimal_,*styles_;
    wxTextCtrl *foreground_,*background_,*font_;
    wxSpinCtrl *size_;
    wxCheckListBox *nesting_;
    int selectedStyle_ = 0;
    bool saveStyle() {
        const auto i = static_cast<size_t>(selectedStyle_);
        const auto previous = candidate_;
        if (!UdlUI::colour(foreground_->GetValue(),candidate_.colours[i]) ||
            !UdlUI::colour(background_->GetValue(),candidate_.backgrounds[i])) return false;
        candidate_.fonts[i] = UdlUI::text(font_->GetValue()); candidate_.fontSizes[i] = size_->GetValue();
        candidate_.bold[i] = bold_->GetValue(); candidate_.italic[i] = italic_->GetValue(); candidate_.underline[i] = underline_->GetValue();
        candidate_.colorStyle[i] = (foregroundEnabled_->GetValue() ? 1 : 0)|(backgroundEnabled_->GetValue() ? 2 : 0);
        candidate_.inheritFontStyle[i] = inheritFontStyle_->GetValue();
        candidate_.nesting[i] = 0;
        for (unsigned int b = 0; b < 27; ++b) if (nesting_->IsChecked(b)) candidate_.nesting[i] |= 1u<<b;
        if (candidate_.colours[i] != previous.colours[i] || candidate_.backgrounds[i] != previous.backgrounds[i] ||
            candidate_.fonts[i] != previous.fonts[i] || candidate_.fontSizes[i] != previous.fontSizes[i] ||
            candidate_.bold[i] != previous.bold[i] || candidate_.italic[i] != previous.italic[i] ||
            candidate_.underline[i] != previous.underline[i] || candidate_.colorStyle[i] != previous.colorStyle[i] ||
            candidate_.inheritFontStyle[i] != previous.inheritFontStyle[i] || candidate_.nesting[i] != previous.nesting[i])
            candidate_.stylePresent[i] = true;
        return true;
    }
    void loadStyle(int i) {
        selectedStyle_ = i; foreground_->SetValue(UdlUI::rgb(candidate_.colours[i]));
        background_->SetValue(UdlUI::rgb(candidate_.backgrounds[i]));
        font_->SetValue(wxString::FromUTF8(candidate_.fonts[i])); size_->SetValue(candidate_.fontSizes[i]);
        bold_->SetValue(candidate_.bold[i]); italic_->SetValue(candidate_.italic[i]); underline_->SetValue(candidate_.underline[i]);
        foregroundEnabled_->SetValue(candidate_.colorStyle[i]&1); backgroundEnabled_->SetValue(candidate_.colorStyle[i]&2);
        inheritFontStyle_->SetValue(candidate_.inheritFontStyle[i]);
        for (unsigned int b = 0; b < 27; ++b) nesting_->Check(b,(candidate_.nesting[i]&(1u<<b)) != 0);
    }
public:
    UdlRulesDialog(wxWindow *parent,const CustomLanguage &language,const EditorSettings &settings = {}) :
        LanguageDialog(parent,wxID_ANY,"高级自定义语言规则",wxDefaultPosition,wxSize(820,720),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),candidate_(language) {
        SetName("udl_rules"); language_.title(this,"UserDefine");
        auto *root = new wxBoxSizer(wxVERTICAL);
        auto *book = new wxNotebook(this,wxID_ANY); root->Add(book,1,wxEXPAND|wxALL,FromDIP(8));
        auto *rules = new wxScrolledWindow(book); rules->SetScrollRate(0,FromDIP(12));
        auto *form = new wxBoxSizer(wxVERTICAL);
        form->Add(new wxStaticText(rules,wxID_ANY,"配对分支按顺序对应，空格分隔；((a b)) 表示同一分支的多个匹配项。\n((EOL)) 匹配 CR/LF/CRLF。双引号跨词关键字允许换行，单引号只允许空格或 Tab。"),0,wxALL,FromDIP(5));
        auto add = [&](const wxString &label,std::string &target,const char *path = nullptr,int id = 0) {
            auto *caption = new wxStaticText(rules,wxID_ANY,label);
            if (path) language_.label(caption,path,id);
            form->Add(caption,0,wxTOP,FromDIP(5));
            auto *ctrl = new wxTextCtrl(rules,wxID_ANY,wxString::FromUTF8(target)); ctrl->SetName(label);
            form->Add(ctrl,0,wxEXPAND); fields_.push_back({ctrl,&target});
        };
        for (size_t i = 0; i < 8; ++i) {
            prefixes_[i] = new wxCheckBox(rules,wxID_ANY,wxString::Format("关键字 %zu 使用前缀匹配",i+1));
            prefixes_[i]->SetName(wxString::Format("udl_prefix_%zu",i));
            const int ids[] = {22121,22221,22321,22421,22471,22521,22571,22621};
            language_.label(prefixes_[i],"UserDefine/Keywords",ids[i]);
            prefixes_[i]->SetValue(candidate_.keywordPrefixes[i]); form->Add(prefixes_[i],0,wxTOP,FromDIP(3));
        }
        add("运算符 1（精确序列）",candidate_.operatorTokens,"UserDefine/Operator",24116);
        add("运算符 2（按完整词）",candidate_.operatorWords,"UserDefine/Operator",24117);
        add("行注释分支起始",candidate_.lineComments,"UserDefine/Comment",23323);
        add("行注释续行",candidate_.lineContinue,"UserDefine/Comment",23324);
        add("行注释提前结束",candidate_.lineClose,"UserDefine/Comment",23325);
        add("块注释分支起始",candidate_.blockOpen,"UserDefine/Comment",23122);
        add("块注释分支结束",candidate_.blockClose,"UserDefine/Comment",23123);
        pure_ = new wxChoice(rules,wxID_ANY); for (const auto *s : {"行注释可在任意位置","只在行首","只允许前导空白"}) pure_->Append(wxString::FromUTF8(s));
        pure_->SetSelection(candidate_.pureLineComment); form->Add(pure_,0,wxEXPAND|wxTOP,FromDIP(5));
        pure_->SetName("udl_comment_position");
        language_.choices(pure_,"UserDefine/Comment",{23004,23005,23006});
        for (size_t i = 0; i < 8; ++i) {
            const int ids[] = {24220,24320,24420,24470,24520,24570,24620,24670};
            add(wxString::Format("分隔符 %zu 起始",i+1),candidate_.delimiters[i].open,"UserDefine/Operator",ids[i]);
            add(wxString::Format("分隔符 %zu 转义",i+1),candidate_.delimiters[i].escape,"UserDefine/Operator",ids[i]+1);
            add(wxString::Format("分隔符 %zu 结束",i+1),candidate_.delimiters[i].close,"UserDefine/Operator",ids[i]+2);
        }
        for (int g = 0; g < 2; ++g) for (int k = 0; k < 3; ++k)
            add(wxString::FromUTF8(std::string(g == 0 ? "代码折叠 2 " : "注释内折叠 ")+(k == 0 ? "起始" : k == 1 ? "中间" : "结束")),
                candidate_.folders[g][k],"UserDefine/Folder",21324+g*100+k);
        const char *numberNames[] = {"数字前缀 1（十进制）","数字前缀 2（允许额外字符 1）","数字额外字符 1",
            "数字额外字符 2（必须带后缀 1）","数字后缀 1","数字后缀 2","数字范围连接符"};
        for (size_t i = 0; i < 7; ++i) add(wxString::FromUTF8(numberNames[i]),candidate_.numbers[i],"UserDefine/Comment",23230+int(i)*2);
        decimal_ = new wxChoice(rules,wxID_ANY); for (const auto *s : {"小数点：点","小数点：逗号","小数点：点或逗号"}) decimal_->Append(wxString::FromUTF8(s));
        decimal_->SetSelection(candidate_.decimalSeparator); form->Add(decimal_,0,wxEXPAND|wxTOP,FromDIP(5));
        decimal_->SetName("udl_decimal_separator"); language_.choices(decimal_,"UserDefine/Comment",{23245,23246,23247});
        foldComments_ = new wxCheckBox(rules,wxID_ANY,"自动折叠多行块注释和连续行注释"); foldComments_->SetValue(candidate_.foldComments);
        compact_ = new wxCheckBox(rules,wxID_ANY,"折叠空白行"); compact_->SetValue(candidate_.foldCompact);
        language_.label(compact_,"UserDefine/Folder",21106);
        separate_ = new wxCheckBox(rules,wxID_ANY,"行注释使用独立样式"); separate_->SetValue(candidate_.separateLineStyle);
        for (auto *c : {foldComments_,compact_,separate_}) form->Add(c,0,wxTOP,FromDIP(5));
        rules->SetSizer(form); rules->FitInside(); book->AddPage(rules,"词法与折叠");
        auto *stylePanel = new wxPanel(book); auto *styleForm = new wxBoxSizer(wxVERTICAL);
        styles_ = new wxChoice(stylePanel,wxID_ANY); styles_->SetName("udl_styles");
        for (size_t i = 0;i < std::size(UdlUI::styleNames);++i) styles_->Append(UdlUI::styleName(i,settings));
        styles_->SetSelection(0); styleForm->Add(styles_,0,wxEXPAND|wxALL,FromDIP(5));
        auto *grid = new wxFlexGridSizer(2,FromDIP(5),FromDIP(8)); grid->AddGrowableCol(1);
        const auto field = [&](const char *label,wxTextCtrl *&ctrl,int id) {
            auto *caption = new wxStaticText(stylePanel,wxID_ANY,wxString::FromUTF8(label));
            language_.label(caption,"UserDefine/StylerDialog",id);
            grid->Add(caption,0,wxALIGN_CENTER_VERTICAL);
            ctrl = new wxTextCtrl(stylePanel,wxID_ANY); ctrl->SetName(wxString::FromUTF8(label)); grid->Add(ctrl,1,wxEXPAND);
        };
        field("前景 RGB（- 使用默认设置）",foreground_,25006); field("背景 RGB（- 使用默认设置）",background_,25007);
        field("字体（空白使用默认设置）",font_,25031);
        grid->Add(new wxStaticText(stylePanel,wxID_ANY,"字号（0 使用默认设置）")); size_ = new wxSpinCtrl(stylePanel,wxID_ANY,{},wxDefaultPosition,wxDefaultSize,wxSP_ARROW_KEYS,0,200); grid->Add(size_,0,wxEXPAND);
        styleForm->Add(grid,0,wxEXPAND|wxALL,FromDIP(5));
        auto *colors = new wxBoxSizer(wxHORIZONTAL);
        foregroundEnabled_ = new wxCheckBox(stylePanel,wxID_ANY,"启用前景色");
        backgroundEnabled_ = new wxCheckBox(stylePanel,wxID_ANY,"启用背景色");
        for (auto *c : {foregroundEnabled_,backgroundEnabled_}) {
            c->SetName(c->GetLabel()); colors->Add(c,0,wxRIGHT,FromDIP(10));
        }
        styleForm->Add(colors,0,wxALL,FromDIP(5));
        inheritFontStyle_ = new wxCheckBox(stylePanel,wxID_ANY,"粗体、斜体和下划线使用默认设置");
        inheritFontStyle_->SetName(inheritFontStyle_->GetLabel());
        styleForm->Add(inheritFontStyle_,0,wxALL,FromDIP(5));
        auto *checks = new wxBoxSizer(wxHORIZONTAL); bold_ = new wxCheckBox(stylePanel,wxID_ANY,"粗体");
        italic_ = new wxCheckBox(stylePanel,wxID_ANY,"斜体"); underline_ = new wxCheckBox(stylePanel,wxID_ANY,"下划线");
        bold_->SetName("udl_bold"); language_.label(bold_,"UserDefine/StylerDialog",25001);
        language_.label(italic_,"UserDefine/StylerDialog",25002); language_.label(underline_,"UserDefine/StylerDialog",25003);
        for (auto *c : {bold_,italic_,underline_}) {
            checks->Add(c,0,wxRIGHT,FromDIP(10));
            c->Bind(wxEVT_CHECKBOX,[this](wxCommandEvent &) { inheritFontStyle_->SetValue(false); });
        }
        styleForm->Add(checks,0,wxALL,FromDIP(5)); styleForm->Add(new wxStaticText(stylePanel,wxID_ANY,"允许在该注释/分隔符内嵌套："),0,wxALL,FromDIP(5));
        nesting_ = new wxCheckListBox(stylePanel,wxID_ANY);
        for (int i = 1; i <= 8; ++i) nesting_->Append(wxString::Format("分隔符 %d",i));
        nesting_->Append("块注释"); nesting_->Append("行注释");
        for (int i = 1; i <= 8; ++i) nesting_->Append(wxString::Format("关键字 %d",i));
        for (const auto *s : {"代码折叠 2 起始","代码折叠 2 中间","代码折叠 2 结束","注释内折叠起始","注释内折叠中间","注释内折叠结束","运算符 1","运算符 2","数字"})
            nesting_->Append(wxString::FromUTF8(s));
        nesting_->SetName("udl_nesting");
        const int nestingIds[] = {25008,25009,25010,25011,25012,25013,25014,25015,25016,25017,
            25018,25019,25020,25021,25022,25023,25024,25025,-1,-1,-1,-1,-1,-1,25026,25027,25028};
        for (size_t i = 0;i < std::size(nestingIds);++i) if (nestingIds[i] >= 0)
            nesting_->SetString(i,wxString::FromUTF8(dialogItem(settings,"UserDefine/StylerDialog",nestingIds[i],
                std::string(nesting_->GetString(i).utf8_string()))));
        styleForm->Add(nesting_,1,wxEXPAND|wxALL,FromDIP(5)); stylePanel->SetSizer(styleForm); book->AddPage(stylePanel,"样式与嵌套");
        root->Add(CreateButtonSizer(wxOK|wxCANCEL),0,wxEXPAND|wxALL,FromDIP(8)); SetSizer(root); loadStyle(0);
        language_.label(FindWindow(wxID_OK),"UserDefine/StylerDialog",1);
        language_.label(FindWindow(wxID_CANCEL),"UserDefine/StylerDialog",2);
        language_.apply(this,settings);
        styles_->Bind(wxEVT_CHOICE,[this](wxCommandEvent &e) {
            if (!saveStyle()) { styles_->SetSelection(selectedStyle_); showInterfaceMessage(this,"色值须为六位 RGB 或 -。","自定义语言",wxOK|wxICON_ERROR); return; }
            loadStyle(e.GetSelection());
        });
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            if (!saveStyle()) { showInterfaceMessage(this,"色值须为六位 RGB 或 -。","自定义语言",wxOK|wxICON_ERROR); return; }
            for (const auto &f : fields_) *f.second = UdlUI::text(f.first->GetValue());
            for (size_t i = 0; i < 8; ++i) candidate_.keywordPrefixes[i] = prefixes_[i]->GetValue();
            candidate_.pureLineComment = pure_->GetSelection(); candidate_.decimalSeparator = decimal_->GetSelection();
            candidate_.foldComments = foldComments_->GetValue(); candidate_.foldCompact = compact_->GetValue(); candidate_.separateLineStyle = separate_->GetValue();
            if (!validateCustomLanguages({candidate_})) { showInterfaceMessage(this,"请检查配对分支、字体、字段长度和规则。","自定义语言",wxOK|wxICON_ERROR); return; }
            EndModal(wxID_OK);
        },wxID_OK);
        CentreOnParent();
    }
    const CustomLanguage &language() const { return candidate_; }
};

#pragma once
#include "DiskDocument.h"
#include "LanguageWindow.h"
#include <wx/wx.h>
#include <wx/checkbox.h>
#include <wx/listctrl.h>

struct DiskSearchRequest {
    enum class Action { Next, Previous, Count, All, ReplaceOne, ReplaceAll, Mark, ClearMarks };
    std::string pattern,replacement;
    DiskDocument::SearchOptions options;
    Action action = Action::Next;
    bool inSelection = false;
    bool purge = true, markLine = false;
};
class DiskSearchDialog final : public LanguageDialog {
    wxTextCtrl *pattern_,*replacement_;
    wxCheckBox *regex_,*matchCase_,*wholeWord_,*wrap_,*dotAll_,*unicode_,*extended_,*selection_;
    DiskSearchRequest request_;
public:
    DiskSearchDialog(wxWindow *parent,const DiskSearchRequest &initial) : LanguageDialog(parent,wxID_ANY,"全文查找与替换",
        wxDefaultPosition,wxSize(680,300),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),request_(initial) {
        auto *root = new wxBoxSizer(wxVERTICAL);
        auto *grid = new wxFlexGridSizer(2,8,8); grid->AddGrowableCol(1);
        grid->Add(new wxStaticText(this,wxID_ANY,"查找"),0,wxALIGN_CENTER_VERTICAL);
        pattern_ = new wxTextCtrl(this,wxID_ANY,wxString::FromUTF8(initial.pattern));
        grid->Add(pattern_,1,wxEXPAND);
        grid->Add(new wxStaticText(this,wxID_ANY,"替换为"),0,wxALIGN_CENTER_VERTICAL);
        replacement_ = new wxTextCtrl(this,wxID_ANY,wxString::FromUTF8(initial.replacement));
        grid->Add(replacement_,1,wxEXPAND); root->Add(grid,0,wxALL|wxEXPAND,12);
        auto *flags = new wxBoxSizer(wxHORIZONTAL);
        auto checkbox = [&](const char *name,bool checked) {
            auto *control = new wxCheckBox(this,wxID_ANY,wxString::FromUTF8(name)); control->SetValue(checked);
            flags->Add(control,0,wxALL,6); return control;
        };
        matchCase_ = checkbox("区分大小写",initial.options.matchCase);
        wholeWord_ = checkbox("整词",initial.options.wholeWord);
        regex_ = checkbox("正则表达式",initial.options.regex);
        dotAll_ = checkbox("点匹配换行",initial.options.dotAll);
        wrap_ = checkbox("循环查找",initial.options.wrap);
        root->Add(flags,0,wxLEFT|wxRIGHT,6);
        flags = new wxBoxSizer(wxHORIZONTAL);
        unicode_ = checkbox("ICU / Unicode（关闭使用 Boost）",initial.options.unicode);
        extended_ = checkbox("扩展转义（非正则）",initial.options.extended);
        selection_ = checkbox("选区内",initial.inSelection);
        root->Add(flags,0,wxLEFT|wxRIGHT,6);
        auto *hint = new wxStaticText(this,wxID_ANY,"搜索完整文档，包含未保存修改。正则引擎与普通编辑器一致，替换支持 $1、$+{名称}、\\n、\\U…\\E。");
        hint->Wrap(630); root->Add(hint,0,wxALL,12);
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        const std::pair<const char *,DiskSearchRequest::Action> actions[] = {
            {"下一个",DiskSearchRequest::Action::Next},{"上一个",DiskSearchRequest::Action::Previous},
            {"计数",DiskSearchRequest::Action::Count},{"查找全部",DiskSearchRequest::Action::All},
            {"替换此处",DiskSearchRequest::Action::ReplaceOne},{"替换全部",DiskSearchRequest::Action::ReplaceAll},
            {"标记",DiskSearchRequest::Action::Mark},{"清除标记",DiskSearchRequest::Action::ClearMarks}};
        for (const auto &item : actions) {
            const auto action = item.second;
            auto *button = new wxButton(this,wxID_ANY,wxString::FromUTF8(item.first)); buttons->Add(button,0,wxALL,3);
            button->Bind(wxEVT_BUTTON,[this,action](wxCommandEvent &) { request_.action = action; EndModal(wxID_OK); });
        }
        root->Add(buttons,0,wxALL,6); SetSizer(root); CentreOnParent(); pattern_->SetFocus(); pattern_->SelectAll();
    }
    DiskSearchRequest request() const {
        auto value = request_;
        value.pattern = pattern_->GetValue().utf8_string(); value.replacement = replacement_->GetValue().utf8_string();
        value.options.matchCase = matchCase_->GetValue(); value.options.wholeWord = wholeWord_->GetValue();
        value.options.regex = regex_->GetValue(); value.options.dotAll = dotAll_->GetValue(); value.options.wrap = wrap_->GetValue();
        value.options.unicode = unicode_->GetValue(); value.options.extended = extended_->GetValue();
        value.inSelection = selection_->GetValue();
        value.options.backwards = value.action == DiskSearchRequest::Action::Previous;
        return value;
    }
};

class DiskSearchResults final : public LanguageDialog {
    class List final : public wxListCtrl {
        std::vector<DiskDocument::Match> matches_;
    public:
        List(wxWindow *parent,const std::vector<DiskDocument::Match> &matches)
            : wxListCtrl(parent,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxLC_REPORT|wxLC_VIRTUAL|wxLC_SINGLE_SEL),matches_(matches) {
            InsertColumn(0,"序号",wxLIST_FORMAT_LEFT,80); InsertColumn(1,"起始字节",wxLIST_FORMAT_LEFT,200);
            InsertColumn(2,"结束字节",wxLIST_FORMAT_LEFT,200); SetItemCount(static_cast<long>(matches_.size()));
        }
        wxString OnGetItemText(long item,long column) const override {
            const auto &match = matches_.at(static_cast<size_t>(item));
            return std::to_string(column == 0 ? static_cast<uint64_t>(item+1) : column == 1 ? match.begin : match.end);
        }
    };
    List *list_;
public:
    DiskSearchResults(wxWindow *parent,const DiskDocument::SearchResult &result) : LanguageDialog(parent,wxID_ANY,"全文搜索结果",
        wxDefaultPosition,wxSize(620,450),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER) {
        auto *root = new wxBoxSizer(wxVERTICAL);
        root->Add(new wxStaticText(this,wxID_ANY,result.limited ?
            wxString::Format("结果超过当前预算，仅显示前 %llu 条；可在偏好设置中提高预算。",
                static_cast<unsigned long long>(result.matches.size())) : wxString::Format("共 %llu 个匹配，双击定位。",
                static_cast<unsigned long long>(result.count))),0,wxALL,10);
        list_ = new List(this,result.matches); root->Add(list_,1,wxALL|wxEXPAND,8);
        root->Add(CreateButtonSizer(wxOK|wxCANCEL),0,wxALL|wxALIGN_RIGHT,8); SetSizer(root);
        list_->Bind(wxEVT_LIST_ITEM_ACTIVATED,[this](wxListEvent &) { EndModal(wxID_OK); });
        CentreOnParent();
    }
    long selection() const { return list_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED); }
};

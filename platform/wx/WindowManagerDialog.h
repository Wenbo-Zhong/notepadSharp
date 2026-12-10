#pragma once
#include "DialogLanguage.h"
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <wx/datetime.h>
#include <algorithm>
#include <functional>
#include <vector>

struct WindowDocument {
    int id = 0;
    wxString name, path, language;
    uint64_t size = 0;
    int64_t modified = 0;
};

// WindowsDlg uses ASCII case folding, numeric runs, then the full path as
// tie-breaker. Equal numbers put the longer spelling first (file02 < file2).
inline int windowNaturalCompare(const wxString &a,const wxString &b) {
    size_t i = 0,j = 0;
    while (i < a.size() && j < b.size()) {
        const auto digit = [](wxUniChar c) { return c >= '0' && c <= '9'; };
        if (digit(a[i]) && digit(b[j])) {
            size_t ae = i,be = j;
            while (ae < a.size() && digit(a[ae])) ++ae;
            while (be < b.size() && digit(b[be])) ++be;
            size_t az = i,bz = j;
            while (az < ae && a[az] == '0') ++az;
            while (bz < be && b[bz] == '0') ++bz;
            if (ae-az != be-bz) return ae-az < be-bz ? -1 : 1;
            for (size_t k = 0;k < ae-az;++k)
                if (a[az+k] != b[bz+k]) return a[az+k] < b[bz+k] ? -1 : 1;
            if (ae-i != be-j) return ae-i > be-j ? -1 : 1;
            i = ae; j = be;
        } else {
            auto x = a[i++].GetValue(),y = b[j++].GetValue();
            if (x >= 'A' && x <= 'Z') x += 'a'-'A';
            if (y >= 'A' && y <= 'Z') y += 'a'-'A';
            if (x != y) return x < y ? -1 : 1;
        }
    }
    return i == a.size() ? j == b.size() ? 0 : -1 : 1;
}
inline void sortWindowDocuments(std::vector<WindowDocument> &rows,int column,bool reverse) {
    std::stable_sort(rows.begin(),rows.end(),[=](const auto &left,const auto &right) {
        const auto &a = reverse ? right : left;
        const auto &b = reverse ? left : right;
        int order = 0;
        if (column == 0) order = windowNaturalCompare(a.name,b.name);
        if (column == 2) order = windowNaturalCompare(a.language,b.language);
        if (column == 3 && a.size != b.size) return a.size < b.size;
        if (column == 4 && a.modified != b.modified) return a.modified < b.modified;
        return order ? order < 0 : windowNaturalCompare(a.path,b.path) < 0;
    });
}

class WindowManagerDialog final : public LanguageDialog {
    DialogLanguage language_;
    std::vector<WindowDocument> rows_;
    wxListCtrl *list_;
    wxTextCtrl *filter_;
    std::function<void(int)> activate_;
    std::function<void(const std::vector<int> &)> save_,close_,order_;
    std::function<void(const std::string &)> copy_;
    int column_ = -1;
    bool reverse_ = false;
    std::vector<int> selected() const {
        std::vector<int> ids;
        for (long n = list_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED);n != -1;
             n = list_->GetNextItem(n,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED))
            ids.push_back(static_cast<int>(list_->GetItemData(n)));
        return ids;
    }
    void refresh() {
        const auto selection = selected();
        list_->DeleteAllItems();
        const auto filter = filter_->GetValue().Lower();
        for (const auto &row : rows_) {
            if (!filter.empty() && !row.name.Lower().Contains(filter) && !row.path.Lower().Contains(filter)) continue;
            const auto n = list_->InsertItem(list_->GetItemCount(),row.name);
            list_->SetItem(n,1,row.path); list_->SetItem(n,2,row.language);
            list_->SetItem(n,3,wxString::Format("%llu",static_cast<unsigned long long>(row.size)));
            if (row.modified) list_->SetItem(n,4,wxDateTime(static_cast<time_t>(row.modified)).FormatISOCombined(' '));
            list_->SetItemData(n,row.id);
            if (std::find(selection.begin(),selection.end(),row.id) != selection.end())
                list_->SetItemState(n,wxLIST_STATE_SELECTED,wxLIST_STATE_SELECTED);
        }
    }
public:
    WindowManagerDialog(wxWindow *parent,std::vector<WindowDocument> rows,int current,
        std::function<void(int)> activate,std::function<void(const std::vector<int> &)> save,
        std::function<void(const std::vector<int> &)> close,std::function<void(const std::vector<int> &)> order,
        std::function<void(const std::string &)> copy,const EditorSettings &settings = {})
        : LanguageDialog(parent,wxID_ANY,"窗口管理",wxDefaultPosition,wxSize(960,540),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),
          rows_(std::move(rows)),activate_(std::move(activate)),save_(std::move(save)),close_(std::move(close)),
          order_(std::move(order)),copy_(std::move(copy)) {
        language_.title(this,"Window");
        auto *root = new wxBoxSizer(wxVERTICAL);
        filter_ = new wxTextCtrl(this,wxID_ANY); filter_->SetHint("按名称或路径筛选");
        root->Add(filter_,0,wxEXPAND|wxALL,8);
        list_ = new wxListCtrl(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxLC_REPORT);
        int column = 0;
        for (const auto &label : {"名称","路径","类型","字节数","修改时间"}) {
            list_->InsertColumn(column,wxString::FromUTF8(label),wxLIST_FORMAT_LEFT,column == 1 ? 300 : 150); ++column;
        }
        const char *columnKeys[] = {"ColumnName","ColumnPath","ColumnType","ColumnSize","ColumnDateTime"};
        for (int n = 0;n < 5;++n) language_.listColumn(list_,n,std::string("Panels/WindowsDlg/")+columnKeys[n]);
        root->Add(list_,1,wxEXPAND|wxLEFT|wxRIGHT,8);
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        const auto button = [&](const wxString &label,const auto &handler,int id,const char *attribute = nullptr) {
            auto *b = new wxButton(this,wxID_ANY,label); buttons->Add(b,0,wxRIGHT,6);
            if (attribute) language_.attribute(b,std::string("Panels/WindowsDlg/")+attribute);
            else language_.label(b,"Window",id);
            b->Bind(wxEVT_BUTTON,handler);
        };
        button("激活",[this](wxCommandEvent &) { const auto ids = selected(); if (ids.size() == 1) { activate_(ids.front()); EndModal(wxID_OK); } },1);
        button("保存",[this](wxCommandEvent &) { save_(selected()); },7002);
        button("关闭标签",[this](wxCommandEvent &) { const auto ids = selected(); EndModal(wxID_OK); close_(ids); },7003);
        button("应用到标签栏",[this](wxCommandEvent &) {
            std::vector<int> ids; for (const auto &row : rows_) ids.push_back(row.id);
            order_(ids);
        },7004);
        button("复制名称",[this](wxCommandEvent &) { copySelected(false); },0,"MenuCopyName");
        button("复制路径",[this](wxCommandEvent &) { copySelected(true); },0,"MenuCopyPath");
        buttons->AddStretchSpacer(); buttons->Add(new wxButton(this,wxID_CANCEL,"取消"));
        root->Add(buttons,0,wxEXPAND|wxALL,8); SetSizer(root);
        refresh();
        for (long n = 0;n < list_->GetItemCount();++n) if (static_cast<int>(list_->GetItemData(n)) == current)
            list_->SetItemState(n,wxLIST_STATE_SELECTED,wxLIST_STATE_SELECTED);
        filter_->Bind(wxEVT_TEXT,[this](wxCommandEvent &) { refresh(); });
        list_->Bind(wxEVT_LIST_COL_CLICK,[this](wxListEvent &e) {
            reverse_ = column_ == e.GetColumn() ? !reverse_ : false; column_ = e.GetColumn();
            sortWindowDocuments(rows_,column_,reverse_); refresh();
        });
        list_->Bind(wxEVT_LIST_ITEM_ACTIVATED,[this](wxListEvent &e) { activate_(static_cast<int>(e.GetData())); EndModal(wxID_OK); });
        language_.apply(this,settings); CentreOnParent();
    }
    void copySelected(bool paths) {
        const auto ids = selected(); std::string text;
        for (const auto &row : rows_) if (std::find(ids.begin(),ids.end(),row.id) != ids.end()) {
            const auto value = (paths ? row.path : row.name).ToUTF8();
            text.append(value.data(),value.length()); text += "\r\n";
        }
        if (!text.empty()) copy_(text);
    }
};

struct SwitcherDocument { int id = 0,group = 0; wxString label; };
class DocumentSwitcherDialog final : public LanguageDialog {
    std::vector<SwitcherDocument> rows_;
    wxListBox *list_;
    std::function<void(int,int)> activate_;
    bool finished_ = false;
public:
    DocumentSwitcherDialog(wxWindow *parent,std::vector<SwitcherDocument> rows,size_t current,bool backwards,
        std::function<void(int,int)> activate)
        : LanguageDialog(parent,wxID_ANY,"切换文档",wxDefaultPosition,wxSize(560,360),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),
          rows_(std::move(rows)),activate_(std::move(activate)) {
        auto *root = new wxBoxSizer(wxVERTICAL);
        root->Add(new wxStaticText(this,wxID_ANY,"Tab / Shift+Tab 选择，松开 Ctrl（⌘）确认，Esc 取消"),0,wxALL,8);
        list_ = new wxListBox(this,wxID_ANY);
        for (const auto &row : rows_) list_->Append(row.label);
        root->Add(list_,1,wxEXPAND|wxALL,8); SetSizer(root);
        if (!rows_.empty()) { list_->SetSelection(static_cast<int>(std::min(current,rows_.size()-1))); cycle(backwards); }
        Bind(wxEVT_CHAR_HOOK,[this](wxKeyEvent &e) {
            if (e.GetKeyCode() == WXK_ESCAPE) { cancel(); return; }
            if (e.GetKeyCode() == WXK_TAB) { cycle(e.ShiftDown()); return; }
            if (e.GetKeyCode() == WXK_RETURN || e.GetKeyCode() == WXK_NUMPAD_ENTER) { commit(); return; }
            e.Skip();
        });
        list_->Bind(wxEVT_KEY_UP,[this](wxKeyEvent &e) {
            if (e.GetKeyCode() == WXK_CONTROL || e.GetKeyCode() == WXK_RAW_CONTROL) commit(); else e.Skip();
        });
        list_->Bind(wxEVT_LISTBOX_DCLICK,[this](wxCommandEvent &) { commit(); });
        CentreOnParent();
    }
    void cycle(bool backwards) {
        if (rows_.empty()) return;
        const auto n = static_cast<int>(rows_.size());
        list_->SetSelection((list_->GetSelection()+n+(backwards ? -1 : 1))%n);
    }
    SwitcherDocument selection() const {
        const auto n = list_->GetSelection(); return n == wxNOT_FOUND ? SwitcherDocument{} : rows_.at(n);
    }
    void commit() {
        if (finished_) return; finished_ = true;
        const auto row = selection();
        if (row.id) activate_(row.id,row.group);
        if (IsModal()) EndModal(wxID_OK); else { Hide(); Destroy(); }
    }
    void cancel() {
        if (finished_) return; finished_ = true;
        if (IsModal()) EndModal(wxID_CANCEL); else { Hide(); Destroy(); }
    }
    void focusList() { list_->SetFocus(); }
    bool finished() const { return finished_; }
};

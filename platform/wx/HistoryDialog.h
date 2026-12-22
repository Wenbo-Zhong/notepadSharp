#pragma once
#include "App.h"
#include "LanguageWindow.h"
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <wx/datetime.h>

class HistoryDialog final : public LanguageDialog {
public:
    void ApplyInterfaceText(const EditorSettings &settings) override {
        LanguageDialog::ApplyInterfaceText(settings);
        for (size_t i=0;i<entries_.size();++i)
            list_->SetItem(i,0,Translate(entries_[i].recovery ? "恢复" : "备份"));
        if (entries_.empty())
            preview_->ChangeValue(Translate("暂无历史版本。保存现有文件或自动恢复快照时会按设置保留版本。"));
    }
    HistoryDialog(wxWindow *parent,App &app)
        : LanguageDialog(parent,wxID_ANY,"版本备份与恢复管理",wxDefaultPosition,wxSize(900,640),
                   wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),app_(app) {
        auto *root = new wxBoxSizer(wxVERTICAL);
        root->Add(new wxStaticText(this,wxID_ANY,"选择版本查看内容；恢复会打开未保存副本。原文件仍由保存操作处理。"),0,wxALL,12);
        list_ = new wxListCtrl(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxLC_REPORT|wxLC_SINGLE_SEL);
        list_->AppendColumn("类型",wxLIST_FORMAT_LEFT,80);
        list_->AppendColumn("时间",wxLIST_FORMAT_LEFT,175);
        list_->AppendColumn("来源",wxLIST_FORMAT_LEFT,440);
        list_->AppendColumn("字节",wxLIST_FORMAT_RIGHT,100);
        root->Add(list_,1,wxEXPAND|wxLEFT|wxRIGHT,12);
        preview_ = new wxTextCtrl(this,wxID_ANY,"",wxDefaultPosition,wxSize(-1,230),wxTE_MULTILINE|wxTE_READONLY|wxTE_DONTWRAP);
        preview_->SetFont(wxFont(wxFontInfo(11).Family(wxFONTFAMILY_TELETYPE)));
        root->Add(preview_,1,wxEXPAND|wxALL,12);
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        restore_ = new wxButton(this,wxID_OPEN,"恢复为副本");
        erase_ = new wxButton(this,wxID_DELETE,"删除选中版本");
        buttons->Add(restore_,0,wxRIGHT,8); buttons->Add(erase_,0,wxRIGHT,8);
        buttons->Add(new wxButton(this,wxID_REFRESH,"刷新"),0);
        buttons->AddStretchSpacer();
        buttons->Add(new wxButton(this,wxID_CANCEL,"关闭"),0);
        root->Add(buttons,0,wxEXPAND|wxLEFT|wxRIGHT|wxBOTTOM,12); SetSizer(root);
        list_->Bind(wxEVT_LIST_ITEM_SELECTED,[this](wxListEvent &) { showPreview(); });
        list_->Bind(wxEVT_LIST_ITEM_ACTIVATED,[this](wxListEvent &) { restoreSelected(); });
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { restoreSelected(); },wxID_OPEN);
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            const auto i = selection();
            if (i >= 0 && app_.deleteVersion(entries_[i].id)) refresh();
        },wxID_DELETE);
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { refresh(); },wxID_REFRESH);
        refresh();
    }
    void refresh() {
        entries_ = app_.historyEntries(); list_->DeleteAllItems(); preview_->Clear();
        restore_->Disable(); erase_->Disable();
        for (size_t i = 0; i < entries_.size(); ++i) {
            const auto &e = entries_[i];
            list_->InsertItem(i,Translate(e.recovery ? "恢复" : "备份"));
            const wxDateTime date(static_cast<time_t>(e.timestamp/1000));
            list_->SetItem(i,1,date.FormatISOCombined(' '));
            list_->SetItem(i,2,wxString::FromUTF8(e.source));
            list_->SetItem(i,3,wxString::FromUTF8(std::to_string(e.size)));
        }
        if (entries_.empty()) preview_->SetValue(Translate("暂无历史版本。保存现有文件或自动恢复快照时会按设置保留版本。"));
        else list_->SetItemState(0,wxLIST_STATE_SELECTED,wxLIST_STATE_SELECTED);
    }
    wxListCtrl *list() const { return list_; }
    wxTextCtrl *preview() const { return preview_; }
private:
    App &app_;
    std::vector<HistoryEntry> entries_;
    wxListCtrl *list_;
    wxTextCtrl *preview_;
    wxButton *restore_, *erase_;
    long selection() const { return list_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED); }
    void showPreview() {
        const auto i = selection(); restore_->Enable(i >= 0); erase_->Enable(i >= 0);
        if (i < 0) return;
        std::string text, error;
        if (!app_.historyPreview(entries_[i].id,text,error)) {
            preview_->SetValue(wxString::FromUTF8(error)); restore_->Disable(); return;
        }
        auto value = wxString::FromUTF8(text);
        if (value.size() > 65536) value = value.Left(65536)+"\n…预览仅显示前 65536 个字符；恢复会载入完整内容。";
        preview_->SetValue(value);
    }
    void restoreSelected() {
        const auto i = selection();
        if (i >= 0 && app_.restoreVersion(entries_[i].id)) EndModal(wxID_OPEN);
    }
};

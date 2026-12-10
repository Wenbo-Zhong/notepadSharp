#pragma once
#include "DiskBytes.h"
#include "DiskSearchDialog.h"

struct DiskByteRequest {
    std::string pattern,replacement,encoding = "UTF-8";
    bool hex = true,inSelection = false;
    DiskByteOptions options;
    DiskSearchRequest::Action action = DiskSearchRequest::Action::Next;
};
class DiskByteDialog final : public LanguageDialog {
    wxTextCtrl *pattern_,*replacement_;
    wxChoice *format_,*encoding_;
    wxCheckBox *wrap_,*selection_;
    DiskByteRequest value_;
public:
    DiskByteDialog(wxWindow *parent,const DiskByteRequest &initial)
        : LanguageDialog(parent,wxID_ANY,"字节查找与替换",wxDefaultPosition,wxDefaultSize,
            wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),value_(initial) {
        auto *root = new wxBoxSizer(wxVERTICAL);
        auto *grid = new wxFlexGridSizer(2,8,8); grid->AddGrowableCol(1);
        auto field = [&](const char *name,const wxString &text) {
            grid->Add(new wxStaticText(this,wxID_ANY,wxString::FromUTF8(name)),0,wxALIGN_CENTER_VERTICAL);
            auto *control = new wxTextCtrl(this,wxID_ANY,text,wxDefaultPosition,wxSize(500,-1));
            grid->Add(control,1,wxEXPAND); return control;
        };
        pattern_ = field("查找",wxString::FromUTF8(initial.pattern));
        replacement_ = field("替换为",wxString::FromUTF8(initial.replacement));
        root->Add(grid,0,wxALL|wxEXPAND,12);
        auto *options = new wxBoxSizer(wxHORIZONTAL);
        format_ = new wxChoice(this,wxID_ANY);
        format_->Append("十六进制"); format_->Append("文本"); format_->SetSelection(initial.hex ? 0 : 1);
        options->Add(format_,0,wxALL,5);
        encoding_ = new wxChoice(this,wxID_ANY);
        for (const auto &name : TextEncoding::choices()) encoding_->Append(wxString::FromUTF8(name));
        if (!encoding_->SetStringSelection(wxString::FromUTF8(initial.encoding))) encoding_->SetSelection(0);
        encoding_->Enable(!initial.hex); options->Add(encoding_,0,wxALL,5);
        format_->Bind(wxEVT_CHOICE,[this](wxCommandEvent &) { encoding_->Enable(format_->GetSelection() == 1); });
        wrap_ = new wxCheckBox(this,wxID_ANY,"循环查找"); wrap_->SetValue(initial.options.wrap);
        selection_ = new wxCheckBox(this,wxID_ANY,"选区内"); selection_->SetValue(initial.inSelection);
        options->Add(wrap_,0,wxALL|wxALIGN_CENTER_VERTICAL,5);
        options->Add(selection_,0,wxALL|wxALIGN_CENTER_VERTICAL,5); root->Add(options,0,wxLEFT|wxRIGHT,7);
        auto *hint = new wxStaticText(this,wxID_ANY,"十六进制示例：DE AD ?? A? ?F。? 匹配一个半字节；替换为留空可删除。文本按所选编码转换为字节，不添加 BOM。");
        hint->Wrap(600); root->Add(hint,0,wxALL,12);
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        using Action = DiskSearchRequest::Action;
        for (const auto &item : {std::pair<const char *,Action>{"下一个",Action::Next},{"上一个",Action::Previous},
                {"计数",Action::Count},{"查找全部",Action::All},{"替换此处",Action::ReplaceOne},{"替换全部",Action::ReplaceAll}}) {
            auto *button = new wxButton(this,wxID_ANY,wxString::FromUTF8(item.first));
            buttons->Add(button,0,wxALL,3);
            button->Bind(wxEVT_BUTTON,[this,action = item.second](wxCommandEvent &) { value_.action = action; EndModal(wxID_OK); });
        }
        root->Add(buttons,0,wxALL,6); SetSizerAndFit(root); CentreOnParent();
        pattern_->SetFocus(); pattern_->SelectAll();
    }
    DiskByteRequest request() const {
        auto request = value_;
        request.pattern = pattern_->GetValue().utf8_string(); request.replacement = replacement_->GetValue().utf8_string();
        request.hex = format_->GetSelection() == 0; request.encoding = encoding_->GetStringSelection().utf8_string();
        request.options.wrap = wrap_->GetValue(); request.inSelection = selection_->GetValue();
        request.options.backwards = request.action == DiskSearchRequest::Action::Previous;
        return request;
    }
};

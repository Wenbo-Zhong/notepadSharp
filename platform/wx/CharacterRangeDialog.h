#pragma once
#include "App.h"
#include "DialogLanguage.h"
#include "NativeMessageDialog.h"
#include <wx/radiobox.h>
#include <wx/spinctrl.h>

class CharacterRangeDialog final : public LanguageDialog {
public:
    CharacterRangeDialog(wxWindow *parent,const CharacterRangeRequest &initial = {},const EditorSettings &settings = {})
        : LanguageDialog(parent,wxID_ANY,"查找字符范围"),settings_(settings) {
        language_.title(this,"FindCharsInRange");
        auto *root = new wxBoxSizer(wxVERTICAL);
        const wxString choices[] = {"非 ASCII（128–255）","ASCII（0–127）","自定义范围"};
        range_ = new wxRadioBox(this,wxID_ANY,"字符字节值",wxDefaultPosition,wxDefaultSize,3,choices);
        range_->SetName("character_range"); language_.radioChoices(range_,"FindCharsInRange",{2901,2902,2903});
        range_->SetSelection(initial.first == 128 && initial.last == 255 ? 0 :
            initial.first == 0 && initial.last == 127 ? 1 : 2);
        root->Add(range_,0,wxEXPAND|wxALL,10);
        auto *row = new wxBoxSizer(wxHORIZONTAL);
        first_ = new wxSpinCtrl(this,wxID_ANY,{},wxDefaultPosition,wxDefaultSize,wxSP_ARROW_KEYS,0,255,initial.first);
        last_ = new wxSpinCtrl(this,wxID_ANY,{},wxDefaultPosition,wxDefaultSize,wxSP_ARROW_KEYS,0,255,initial.last);
        row->Add(new wxStaticText(this,wxID_ANY,"从"),0,wxALIGN_CENTER_VERTICAL|wxRIGHT,5);
        row->Add(first_,1); row->Add(new wxStaticText(this,wxID_ANY,"到"),0,wxALIGN_CENTER_VERTICAL|wxALL,5); row->Add(last_,1);
        root->Add(row,0,wxEXPAND|wxLEFT|wxRIGHT,10);
        const wxString directions[] = {"向上","向下"};
        backwards_ = new wxRadioBox(this,wxID_ANY,"方向",wxDefaultPosition,wxDefaultSize,2,directions);
        backwards_->SetName("character_direction"); backwards_->SetSelection(initial.backwards ? 0 : 1);
        language_.label(backwards_,"FindCharsInRange",2908);
        language_.radioChoices(backwards_,"FindCharsInRange",{2906,2907});
        wrap_ = new wxCheckBox(this,wxID_ANY,"循环查找"); wrap_->SetValue(initial.wrap);
        wrap_->SetName("character_wrap"); language_.label(wrap_,"FindCharsInRange",2909);
        root->Add(backwards_,0,wxALL,10); root->Add(wrap_,0,wxLEFT|wxRIGHT|wxBOTTOM,10);
        root->Add(CreateButtonSizer(wxOK|wxCANCEL),0,wxEXPAND|wxALL,10); SetSizerAndFit(root);
        language_.label(FindWindow(wxID_OK),"FindCharsInRange",2910);
        language_.label(FindWindow(wxID_CANCEL),"FindCharsInRange",2);
        language_.apply(this,settings); Fit();
        auto update = [this] { first_->Enable(range_->GetSelection() == 2); last_->Enable(range_->GetSelection() == 2); };
        update(); range_->Bind(wxEVT_RADIOBOX,[update](wxCommandEvent &) { update(); });
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            if (first_->GetValue() > last_->GetValue() && range_->GetSelection() == 2) {
                showNativeMessage(this,nativeMessage(settings_,"FindCharRangeValueError","字符范围",
                    "请输入 0–255 范围内的值；起始值不能大于结束值。")); return;
            }
            EndModal(wxID_OK);
        },wxID_OK);
    }
    CharacterRangeRequest request() const {
        CharacterRangeRequest r;
        r.first = range_->GetSelection() == 0 ? 128 : range_->GetSelection() == 1 ? 0 : first_->GetValue();
        r.last = range_->GetSelection() == 0 ? 255 : range_->GetSelection() == 1 ? 127 : last_->GetValue();
        r.backwards = backwards_->GetSelection() == 0; r.wrap = wrap_->GetValue(); r.cancelled = false; return r;
    }
private:
    wxRadioBox *range_;
    wxSpinCtrl *first_,*last_;
    wxRadioBox *backwards_;
    wxCheckBox *wrap_;
    EditorSettings settings_;
    DialogLanguage language_;
};

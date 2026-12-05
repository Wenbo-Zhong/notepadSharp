#pragma once
#include "Tools.h"
#include "DialogLanguage.h"
#include <wx/wx.h>
#include <wx/spinctrl.h>
#include <array>

class PrintSettingsDialog final : public LanguageDialog {
    PrintSettings settings_;
    DialogLanguage language_;
    wxCheckBox *lines_,*formFeed_;
    wxChoice *mode_;
    struct BandControls {
        std::array<wxTextCtrl *,4> text;
        wxSpinCtrl *size;
        wxCheckBox *bold,*italic;
    } bands_[2];
public:
    PrintSettingsDialog(wxWindow *parent,const PrintSettings &settings,const EditorSettings &language = {}):
        LanguageDialog(parent,wxID_ANY,"打印设置",wxDefaultPosition,wxSize(760,640),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),settings_(settings) {
        language_.title(this,"Preference/Print");
        auto *root = new wxBoxSizer(wxVERTICAL);
        lines_ = new wxCheckBox(this,wxID_ANY,"打印行号"); lines_->SetValue(settings.lineNumbers);
        formFeed_ = new wxCheckBox(this,wxID_ANY,"遇到换页符（FF）换页"); formFeed_->SetValue(settings.formFeedPageBreak);
        lines_->SetName("print_line_numbers"); formFeed_->SetName("print_form_feed");
        language_.label(lines_,"Preference/Print",6601); language_.label(formFeed_,"Preference/Print",6616);
        auto *options = new wxBoxSizer(wxHORIZONTAL);
        options->Add(lines_,0,wxRIGHT,20); options->Add(formFeed_);
        root->Add(options,0,wxALL,12);
        auto *row = new wxBoxSizer(wxHORIZONTAL);
        auto *colour = new wxStaticText(this,wxID_ANY,"颜色模式"); language_.label(colour,"Preference/Print",6602);
        row->Add(colour,0,wxALIGN_CENTER_VERTICAL|wxRIGHT,10);
        mode_ = new wxChoice(this,wxID_ANY);
        for (const auto *name : {"屏幕颜色","反转亮度","黑字白底","彩色白底","彩色白底（保留默认背景）"}) mode_->Append(wxString::FromUTF8(name));
        mode_->SetSelection(settings.syntaxColours ? settings.colourMode : 2); row->Add(mode_,1); root->Add(row,0,wxEXPAND|wxLEFT|wxRIGHT,12);
        mode_->SetName("print_colour"); language_.choices(mode_,"Preference/Print",{6603,6604,6605,6606,-1});
        for (int n = 0;n < 2;++n) {
            const auto &band = n ? settings.footer : settings.header; auto &controls = bands_[n];
            auto *box = new wxStaticBoxSizer(wxVERTICAL,this,n ? "页脚" : "页眉");
            language_.label(box->GetStaticBox(),"Preference/Print",n ? 6719 : 6708);
            auto *grid = new wxFlexGridSizer(2,8,8); grid->AddGrowableCol(1);
            int i = 0;
            for (const auto &field : {std::pair<const char *,const std::string *>{"左侧",&band.left},{"中间",&band.middle},
                {"右侧",&band.right},{"字体（留空使用系统字体）",&band.font}}) {
                auto *caption = new wxStaticText(this,wxID_ANY,wxString::FromUTF8(field.first));
                if (i < 3) language_.label(caption,"Preference/Print",(n ? 6720 : 6709)+i);
                grid->Add(caption,0,wxALIGN_CENTER_VERTICAL);
                controls.text[i] = new wxTextCtrl(this,wxID_ANY,wxString::FromUTF8(*field.second));
                controls.text[i]->SetName(wxString::Format("print_%s_%d",n ? "footer" : "header",i));
                grid->Add(controls.text[i++],1,wxEXPAND);
            }
            box->Add(grid,1,wxEXPAND|wxALL,8);
            auto *fonts = new wxBoxSizer(wxHORIZONTAL);
            fonts->Add(new wxStaticText(this,wxID_ANY,"字号（0 = 9 pt）"),0,wxALIGN_CENTER_VERTICAL|wxRIGHT,8);
            controls.size = new wxSpinCtrl(this,wxID_ANY); controls.size->SetRange(0,200); controls.size->SetValue(band.size);
            fonts->Add(controls.size,0,wxRIGHT,14);
            controls.bold = new wxCheckBox(this,wxID_ANY,"粗体"); controls.bold->SetValue(band.style&1); fonts->Add(controls.bold,0,wxRIGHT,14);
            controls.italic = new wxCheckBox(this,wxID_ANY,"斜体"); controls.italic->SetValue(band.style&2); fonts->Add(controls.italic);
            language_.label(controls.bold,"Preference/Print",n ? 6717 : 6706);
            language_.label(controls.italic,"Preference/Print",n ? 6718 : 6707);
            box->Add(fonts,0,wxALL,8); root->Add(box,1,wxEXPAND|wxALL,12);
        }
        root->Add(new wxStaticText(this,wxID_ANY,
            "变量：$(FILE_NAME)  $(FULL_CURRENT_PATH)  $(CURRENT_PRINTING_PAGE)\n"
            "$(SHORT_DATE)  $(LONG_DATE)  $(TIME)；留空可关闭页眉或页脚。边距在“页面设置”中调整。"),0,wxLEFT|wxRIGHT|wxBOTTOM,12);
        root->Add(CreateStdDialogButtonSizer(wxOK|wxCANCEL),0,wxEXPAND|wxALL,12);
        SetSizer(root); language_.apply(this,language); CentreOnParent();
    }
    PrintSettings settings() const {
        auto value = settings_; value.lineNumbers = lines_->GetValue(); value.formFeedPageBreak = formFeed_->GetValue();
        value.colourMode = mode_->GetSelection(); value.syntaxColours = value.colourMode != 2;
        for (int n = 0;n < 2;++n) {
            auto &band = n ? value.footer : value.header; const auto &controls = bands_[n];
            int i = 0;
            for (auto *field : {&band.left,&band.middle,&band.right,&band.font}) {
                *field = controls.text[i++]->GetValue().utf8_string();
            }
            band.size = controls.size->GetValue(); band.style = (controls.bold->GetValue() ? 1 : 0)|(controls.italic->GetValue() ? 2 : 0);
        }
        return value;
    }
};

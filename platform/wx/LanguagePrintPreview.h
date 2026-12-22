#pragma once
#include "DialogLanguage.h"
#include <wx/print.h>
#include <wx/regex.h>
#include <algorithm>
#include <limits>

class LanguagePreviewBar final : public LanguageWindow<wxPreviewControlBar> {
    DialogLanguage language_;
public:
    using LanguageWindow<wxPreviewControlBar>::LanguageWindow;
    void CreateButtons() override {
        wxPreviewControlBar::CreateButtons();
        std::vector<wxWindow *> children;
        for (auto *child : GetChildren()) children.push_back(child);
        std::stable_sort(children.begin(),children.end(),[](auto *a,auto *b) {
            return a->GetPosition().x < b->GetPosition().x;
        });
        for (auto *child : children) {
            switch (child->GetId()) {
            case wxID_PREVIEW_CLOSE: child->SetLabel("关闭"); language_.misc(child,"notepadsharp-preview-close"); break;
            case wxID_PREVIEW_PRINT: language_.tooltip(child,"notepadsharp-preview-print","打印"); break;
            case wxID_PREVIEW_FIRST: language_.tooltip(child,"notepadsharp-preview-first","首页"); break;
            case wxID_PREVIEW_PREVIOUS: language_.tooltip(child,"notepadsharp-preview-previous","上一页"); break;
            case wxID_PREVIEW_NEXT: language_.tooltip(child,"notepadsharp-preview-next","下一页"); break;
            case wxID_PREVIEW_LAST: language_.tooltip(child,"notepadsharp-preview-last","末页"); break;
            case wxID_PREVIEW_GOTO: language_.tooltip(child,"notepadsharp-preview-goto","跳转"); break;
            case wxID_PREVIEW_ZOOM_IN: language_.tooltip(child,"notepadsharp-preview-zoom-in","放大"); break;
            case wxID_PREVIEW_ZOOM_OUT: language_.tooltip(child,"notepadsharp-preview-zoom-out","缩小"); break;
            default:
                if (auto *label = dynamic_cast<wxStaticText *>(child)) {
                    if (label->GetLabel().Contains("Zoom")) {
                        label->SetLabel("缩放"); language_.misc(label,"notepadsharp-preview-zoom");
                    } else if (label->GetLabel().Contains("Page")) {
                        label->SetLabel("页码"); language_.misc(label,"notepadsharp-preview-page");
                    }
                }
                break;
            }
        }
        // wx 3.3 already supplies a sizer with native button groups and spacers.
        // Earlier ports use positioned children; give those a sizer for RTL layout.
        if (!GetSizer()) {
            auto *sizer = new wxBoxSizer(wxHORIZONTAL);
            for (auto *child : children) sizer->Add(child,0,wxALIGN_CENTER_VERTICAL|wxALL,FromDIP(3));
            SetSizer(sizer);
        }
    }
    void ConfigureLanguage(const EditorSettings &settings) { language_.apply(this,settings); }
};

class LanguagePrintPreview final : public LanguageWindow<wxPreviewFrame> {
    EditorSettings settings_;
    long statusPage_ = 0, statusPages_ = 0;
    void updatePageStatus() {
        auto text = wxString::FromUTF8(nativeMiscString(settings_,
            statusPages_ ? "notepadsharp-preview-status-pages" : "notepadsharp-preview-status-page",
            statusPages_ ? "第 $PAGE$ 页，共 $PAGES$ 页" : "第 $PAGE$ 页"));
        text.Replace("$PAGE$",wxString::Format("%ld",statusPage_));
        text.Replace("$PAGES$",wxString::Format("%ld",statusPages_));
        wxPreviewFrame::SetStatusText(text);
    }
public:
    LanguagePrintPreview(wxPrintPreview *preview,wxWindow *parent,const EditorSettings &settings,wxSize size)
        : LanguageWindow<wxPreviewFrame>(preview,parent,"打印预览",wxDefaultPosition,size),settings_(settings) {
        SetName("print_preview");
        ConfigureLanguage(settings);
        Bind(InterfaceLanguageChanged,[this](wxCommandEvent &event) {
            ConfigureLanguage(*static_cast<const EditorSettings *>(event.GetClientData()));
        });
    }
    void CreateControlBar() override {
        auto *bar = new LanguagePreviewBar(m_printPreview,wxPREVIEW_DEFAULT|wxPREVIEW_PRINT,this);
        m_controlBar = bar; bar->CreateButtons(); bar->ConfigureLanguage(settings_);
    }
    void SetStatusText(const wxString &text,int number = 0) override {
        // Recognize wx's own localized page status. User catalogue strings are
        // substituted as literal tokens, never used as printf format strings.
        if (number == 0) {
            wxRegEx digits("[0-9]+");
            wxString tail = text;
            long page = 0, pages = 0;
            if (digits.Matches(tail)) {
                size_t start = 0, length = 0;
                digits.GetMatch(&start,&length);
                digits.GetMatch(tail).ToLong(&page);
                tail = tail.Mid(start+length);
                if (digits.Matches(tail)) digits.GetMatch(tail).ToLong(&pages);
            }
            if (page > 0 && page <= std::numeric_limits<int>::max() &&
                pages >= 0 && pages <= std::numeric_limits<int>::max() &&
                text == (pages ? wxString::Format(_("Page %d of %d"),int(page),int(pages)) :
                                 wxString::Format(_("Page %d"),int(page)))) {
                statusPage_ = page; statusPages_ = pages; updatePageStatus(); return;
            }
            statusPage_ = statusPages_ = 0;
        }
        wxPreviewFrame::SetStatusText(text,number);
    }
    void ConfigureLanguage(const EditorSettings &settings) {
        settings_ = settings;
        SetTitle(wxString::FromUTF8(nativeMiscString(settings,"notepadsharp-preview-title","打印预览")));
        SetLayoutDirection(nativeInterfaceRightToLeft(settings) ? wxLayout_RightToLeft : wxLayout_LeftToRight);
        if (auto *bar = dynamic_cast<LanguagePreviewBar *>(m_controlBar)) bar->ConfigureLanguage(settings);
        if (statusPage_) updatePageStatus();
        Layout();
    }
};

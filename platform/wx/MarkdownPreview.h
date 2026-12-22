#pragma once
#include "DocumentTools.h"
#include "AtomicFile.h"
#include "MarkdownImages.h"
#include "LanguageWindow.h"
#include "DialogLanguage.h"
#include <wx/wx.h>
#include <wx/html/htmlwin.h>
#include <wx/filedlg.h>
#include <functional>
#include <wx/timer.h>

class OfflineHtmlWindow final : public wxHtmlWindow {
    std::function<bool(const wxString &)> resource_;
public:
    explicit OfflineHtmlWindow(wxWindow *parent,std::function<bool(const wxString &)> resource = {})
        : wxHtmlWindow(parent,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxHW_SCROLLBAR_AUTO),resource_(std::move(resource)) {}
    wxHtmlOpeningStatus OnOpeningURL(wxHtmlURLType type,const wxString &url,wxString *) const override {
        return type == wxHTML_URL_IMAGE && resource_ && resource_(url) ? wxHTML_OPEN : wxHTML_BLOCK;
    }
    void OnLinkClicked(const wxHtmlLinkInfo &link) override {
        const auto &url = link.GetHref();
        if (url.StartsWith("#")) { ScrollToAnchor(url.Mid(1)); return; }
        if (url.StartsWith("https://") || url.StartsWith("http://") || url.StartsWith("mailto:"))
            wxLaunchDefaultBrowser(url);
    }
};
class MarkdownPreview final : public LanguageFrame {
    OfflineHtmlWindow *html_ = nullptr;
    wxStaticText *status_ = nullptr;
    std::function<bool(std::string &,std::string &)> snapshot_;
    std::string rendered_,source_,directory_;
    MarkdownImages images_;
    wxTimer timer_;
    wxCheckBox *live_ = nullptr;
    std::function<ResourceLimits()> limitsProvider_;
    ResourceLimits renderedLimits_;
    DialogLanguage language_;
    EditorSettings languageSettings_;
    wxString name_;
    std::string statusText() const {
        return nativeMiscString(languageSettings_,"notepadsharp-markdown-status",
            "GFM · 表格 / 任务 / 脚注 / 公式 · 本地图片 · 远程图片可点击打开");
    }
public:
    MarkdownPreview(wxWindow *parent,const wxString &name,std::function<bool(std::string &,std::string &)> snapshot,
                    std::string directory = {},std::function<ResourceLimits()> limits = {},const EditorSettings &settings = {})
        : LanguageFrame(parent,wxID_ANY,"Markdown 预览 — "+name,wxDefaultPosition,wxSize(800,650)),
          snapshot_(std::move(snapshot)),directory_(std::move(directory)),timer_(this),limitsProvider_(std::move(limits)),name_(name) {
        SetName("markdown_preview");
        auto *root = new wxBoxSizer(wxVERTICAL), *buttons = new wxBoxSizer(wxHORIZONTAL);
        auto *refresh = new wxButton(this,wxID_ANY,"刷新"), *save = new wxButton(this,wxID_ANY,"导出 HTML");
        live_ = new wxCheckBox(this,wxID_ANY,"自动刷新"); live_->SetValue(true);
        refresh->SetName("markdown_refresh"); save->SetName("markdown_export"); live_->SetName("markdown_live");
        language_.misc(refresh,"notepadsharp-refresh");
        language_.misc(save,"notepadsharp-markdown-export");
        language_.misc(live_,"notepadsharp-markdown-live");
        buttons->Add(refresh,0,wxRIGHT,FromDIP(8)); buttons->Add(save); buttons->Add(live_,0,wxLEFT|wxALIGN_CENTER_VERTICAL,FromDIP(12));
        root->Add(buttons,0,wxALL,FromDIP(8));
        html_ = new OfflineHtmlWindow(this,[this](const wxString &url) { return images_.allows(url); });
        html_->SetStandardFonts(15); html_->SetBorders(FromDIP(24));
        root->Add(html_,1,wxEXPAND);
        status_ = new wxStaticText(this,wxID_ANY,"");
        root->Add(status_,0,wxALL,FromDIP(8)); SetSizer(root);
        refresh->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { reload(); });
        save->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            if (rendered_.empty()) return;
            wxFileDialog dialog(this,wxString::FromUTF8(nativeMiscString(languageSettings_,
                "notepadsharp-markdown-export-title","导出预览")),{},"preview.html","HTML|*.html",wxFD_SAVE|wxFD_OVERWRITE_PROMPT);
            if (dialog.ShowModal() != wxID_OK) return;
            const auto selected = dialog.GetPath(); const auto path = selected.ToUTF8(); std::string error;
            const auto output = "<!doctype html>" + images_.exportHtml(rendered_);
            if (!writeFileAtomic(std::string(path.data(),path.length()),output,error))
                status_->SetLabel(wxString::FromUTF8(error));
        });
        Bind(wxEVT_TIMER,[this](wxTimerEvent &) { if (live_->GetValue() && IsShown()) reload(false); });
        Bind(InterfaceLanguageChanged,[this](wxCommandEvent &event) {
            ConfigureLanguage(*static_cast<const EditorSettings *>(event.GetClientData())); event.Skip();
        });
        timer_.Start(750); reload(); ConfigureLanguage(settings); CentreOnParent();
        if (settings.interfaceLanguage.empty() && settings.dialogTranslations.empty())
            SetLayoutDirection(wxLayout_Default);
    }
    void ConfigureLanguage(const EditorSettings &settings) {
        languageSettings_ = settings;
        SetTitle(wxString::FromUTF8(nativeMiscString(settings,"notepadsharp-markdown-title","Markdown 预览"))+" — "+name_);
        language_.apply(this,settings);
        if (!rendered_.empty()) status_->SetLabel(wxString::FromUTF8(statusText()));
    }
    void reload(bool force = true) {
        std::string text,error,html;
        if (!snapshot_(text,error)) { status_->SetLabel(wxString::FromUTF8(error)); timer_.Stop(); return; }
        const auto limits = limitsProvider_ ? limitsProvider_() : ResourceLimits{};
        if (!force && text == source_ && limits == renderedLimits_) return;
        // Keep old resources alive until the replacement page has rendered successfully.
        auto nextImages = std::make_unique<MarkdownImages>();
        DocumentTools::MarkdownOptions options;
        options.resources = limits;
        options.image = [&](const std::string &url,const std::string &alt) { return nextImages->local(url,alt,directory_); };
        options.math = [&](const std::string &tex,bool display) { return nextImages->math(tex,display,limits); };
        if (!DocumentTools::markdown(text,html,error,options)) { status_->SetLabel(wxString::FromUTF8(error)); return; }
        const int scroll = html_->GetScrollPos(wxVERTICAL);
        images_.clear(); images_ = std::move(*nextImages);
        rendered_ = std::move(html); source_ = std::move(text);
        renderedLimits_ = limits;
        html_->SetPage(wxString::FromUTF8(rendered_)); html_->Scroll(-1,scroll);
        status_->SetLabel(wxString::FromUTF8(statusText()));
    }
    OfflineHtmlWindow *window() const { return html_; }
    std::string exportHtml() const { return "<!doctype html>"+images_.exportHtml(rendered_); }
    size_t imageCount() const { return images_.count(); }
};

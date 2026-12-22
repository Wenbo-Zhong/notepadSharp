#pragma once
#include <wx/wx.h>
#include "NativeEditor.h"
#include "Settings.h"
#include <wx/notebook.h>
#include <wx/listbook.h>
#include <wx/listctrl.h>
#include <wx/treectrl.h>
#include <wx/srchctrl.h>
#include <wx/spinctrl.h>
#include <wx/weakref.h>
#include <wx/settings.h>
#include <algorithm>
#include <vector>

// Interface chrome is independent of syntax colours and document fonts.
struct ApplePalette {
    wxColour surface,content,text,secondary,separator,accent,selection;
    bool dark = false;
    static ApplePalette current(const EditorSettings *settings = nullptr) {
        const bool systemDark = wxSystemSettings::GetAppearance().IsDark();
        const bool dark = systemDark || (settings && settings->theme == "Dark");
        auto accent = wxSystemSettings::GetColour(wxSYS_COLOUR_HIGHLIGHT);
        return dark ? ApplePalette{wxColour(30,30,32),wxColour(38,38,40),wxColour(245,245,247),
            wxColour(174,174,178),wxColour(64,64,68),accent,wxColour(48,65,86),true} :
            ApplePalette{wxColour(245,245,247),*wxWHITE,wxColour(29,29,31),
            wxColour(81,81,84),wxColour(216,216,220),accent,wxColour(227,237,248),false};
    }
};

#ifdef __APPLE__
void appleWindowAppearance(wxWindow *window,bool dark);
void appleSettingsSidebar(wxWindow *window);
#else
inline void appleWindowAppearance(wxWindow *,bool) {}
inline void appleSettingsSidebar(wxWindow *) {}
#endif

class AppleDesign {
    struct Entry {
        wxWeakRef<wxWindow> window;
        wxColour surface,text;
        wxFont original;
        bool sized = false,customFont = false;
        wxSizer *styledSizer = nullptr;
    };
    std::vector<Entry> entries_;
    bool applying_ = false;
    static void spaceSizer(wxSizer *sizer,wxWindow *window,bool dialogRoot = false) {
        if (!sizer) return;
        if (auto *grid = dynamic_cast<wxGridSizer *>(sizer)) {
            grid->SetHGap(std::max(grid->GetHGap(),window->FromDIP(12)));
            grid->SetVGap(std::max(grid->GetVGap(),window->FromDIP(8)));
        }
        for (auto *item : sizer->GetChildren()) {
            if (item->GetBorder() > 0)
                item->SetBorder(std::max(item->GetBorder(),window->FromDIP(dialogRoot ? 20 : 8)));
            if (item->IsSizer()) spaceSizer(item->GetSizer(),window);
        }
    }
    void applyWindow(wxWindow *window,const EditorSettings *settings,const ApplePalette &palette) {
        // Never apply interface typography or colours to a Scintilla document.
        if (dynamic_cast<NativeEditor *>(window) || dynamic_cast<wxStyledTextCtrl *>(window)) return;
        auto found = std::find_if(entries_.begin(),entries_.end(),[&](const auto &entry) {
            return entry.window.get() == window;
        });
        if (found == entries_.end()) {
            entries_.push_back({window,{}, {},window->GetFont()}); found = std::prev(entries_.end());
        }
        const bool content = dynamic_cast<wxListCtrl *>(window) || dynamic_cast<wxTreeCtrl *>(window) ||
            dynamic_cast<wxTextCtrl *>(window) || dynamic_cast<wxComboBox *>(window);
        const auto background = content ? palette.content : palette.surface;
        if (found->surface != background) {
            if (window->IsTopLevel()) appleWindowAppearance(window,palette.dark);
            window->SetBackgroundColour(background); found->surface = background;
        }
        if (found->text != palette.text) {
            window->SetForegroundColour(palette.text); found->text = palette.text;
        }
        const bool custom = settings && (!settings->dialogFontFace.empty() || settings->dialogFontSize);
        if (!found->sized || custom != found->customFont) {
            // Respect explicit dialog fonts; otherwise use the native UI face.
            if (!custom) {
                auto font = found->original.IsOk() ? found->original :
                    wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
                font.SetPointSize(std::max(13,font.GetPointSize()));
                if (window->GetFont() != font) window->SetFont(font);
            }
            if (!found->sized) {
                const bool button = dynamic_cast<wxButton *>(window);
                const bool entry = dynamic_cast<wxChoice *>(window) || dynamic_cast<wxComboBox *>(window) ||
                    dynamic_cast<wxSearchCtrl *>(window) || dynamic_cast<wxSpinCtrl *>(window) ||
                    (dynamic_cast<wxTextCtrl *>(window) && !window->HasFlag(wxTE_MULTILINE));
                if (button || entry) {
                    auto minimum = window->GetMinSize();
                    minimum.y = std::max(minimum.y,window->FromDIP(28));
                    window->SetMinSize(minimum);
                }
                if (auto *tree = dynamic_cast<wxTreeCtrl *>(window)) tree->SetIndent(window->FromDIP(18));
                if (auto *list = dynamic_cast<wxListCtrl *>(window)) {
                    list->SetSingleStyle(wxLC_HRULES,false);
                    list->SetSingleStyle(wxLC_VRULES,false);
                }
                // Visible native focus and native button drawing remain intact.
                if (auto *buttonControl = dynamic_cast<wxButton *>(window))
                    if (buttonControl->GetName() == wxButtonNameStr)
                        buttonControl->SetName(buttonControl->GetLabel());
            }
            found->sized = true; found->customFont = custom;
        }
        if (window->GetSizer() && found->styledSizer != window->GetSizer()) {
            spaceSizer(window->GetSizer(),window,dynamic_cast<wxDialog *>(window) != nullptr);
            found->styledSizer = window->GetSizer();
        }
        if (window->GetName() == "settings_sidebar") appleSettingsSidebar(window);
        for (auto *child : window->GetChildren())
            if (!child->IsTopLevel()) applyWindow(child,settings,palette);
    }
public:
    void apply(wxWindow *window,const EditorSettings *settings = nullptr) {
        // Native appearance/font changes can synchronously request another
        // layout. Keep the cache stable until the current walk completes.
        if (applying_) return;
        applying_ = true;
        struct Reset { bool &flag; ~Reset() { flag = false; } } reset{applying_};
        entries_.erase(std::remove_if(entries_.begin(),entries_.end(),[](const auto &entry) {
            return !entry.window;
        }),entries_.end());
        applyWindow(window,settings,ApplePalette::current(settings));
    }
};

#ifdef __APPLE__
wxBitmap appleToolbarSymbol(int originalCommand,int pixels,double scale,bool disabled,bool dark);
#else
inline wxBitmap appleToolbarSymbol(int,int,double,bool,bool) { return {}; }
#endif

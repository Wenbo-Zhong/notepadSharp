#pragma once
#include "Settings.h"
#include "NativeEditor.h"
#include <wx/wx.h>
#include <wx/stc/stc.h>
#include <wx/weakref.h>
#include <vector>
#include <functional>
#include <algorithm>

class DialogFont {
    struct Original { wxWeakRef<wxWindow> window; wxFont font; bool applied = false; };
    mutable std::vector<Original> originals_;
public:
    void apply(wxWindow *window,const EditorSettings &settings) const {
        originals_.erase(std::remove_if(originals_.begin(),originals_.end(),[](const auto &entry) {
            return !entry.window;
        }),originals_.end());
        std::vector<wxWindow *> controls;
        std::function<void(wxWindow *)> capture = [&](wxWindow *control) {
            if (dynamic_cast<NativeEditor *>(control) || dynamic_cast<wxStyledTextCtrl *>(control)) return;
            controls.push_back(control);
            auto found = std::find_if(originals_.begin(),originals_.end(),[&](const auto &entry) {
                return entry.window.get() == control;
            });
            if (found == originals_.end()) {
                auto baseline = control->GetFont();
                const auto parent = std::find_if(originals_.begin(),originals_.end(),[&](const auto &entry) {
                    return entry.window.get() == control->GetParent();
                });
                if (parent != originals_.end() && parent->applied && baseline == control->GetParent()->GetFont())
                    baseline = parent->font;
                originals_.push_back({control,baseline});
            }
            for (auto *child : control->GetChildren()) if (!child->IsTopLevel()) capture(child);
        };
        capture(window);
        const bool custom = !settings.dialogFontFace.empty() || settings.dialogFontSize;
        for (auto *control : controls) {
            auto found = std::find_if(originals_.begin(),originals_.end(),[&](const auto &entry) {
                return entry.window.get() == control;
            });
            if (!custom && !found->applied) continue;
            auto font = found->font;
            if (!font.IsOk()) font = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
            if (!settings.dialogFontFace.empty()) font.SetFaceName(wxString::FromUTF8(settings.dialogFontFace));
            if (settings.dialogFontSize) font.SetPointSize(settings.dialogFontSize);
            control->SetFont(font); control->InvalidateBestSize();
            found->applied = custom;
        }
    }
};

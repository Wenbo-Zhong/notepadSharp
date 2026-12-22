#pragma once
#include "DialogTranslations.h"
#include "NativeLanguage.h"
#include "LanguageWindow.h"
#include "DialogFont.h"
#include <wx/wx.h>
#include <wx/bookctrl.h>
#include <wx/choice.h>
#include <wx/radiobox.h>
#include <wx/listctrl.h>
#include <functional>

inline const wxEventTypeTag<wxCommandEvent> InterfaceLanguageChanged(wxNewEventType());
inline void refreshInterfaceLanguage(wxWindow *window,const EditorSettings &settings) {
    wxCommandEvent event(InterfaceLanguageChanged);
    event.SetClientData(const_cast<EditorSettings *>(&settings));
    event.SetEventObject(window); event.StopPropagation();
    window->GetEventHandler()->ProcessEvent(event);
    if (auto *layout = dynamic_cast<LanguageLayout *>(window)) layout->ApplyInterfaceText(settings);
    for (auto *child : window->GetChildren()) refreshInterfaceLanguage(child,settings);
}

// Bind resource identities to display properties, keeping data and event IDs intact.
class DialogLanguage {
    std::vector<std::function<void(const EditorSettings &)>> bindings_;
    DialogFont font_;
    mutable wxWindow *boundWindow_ = nullptr;
    static wxString W(const std::string &text) { return wxString::FromUTF8(text); }
    static std::string U(const wxString &text) { return std::string(text.utf8_string()); }
public:
    void tooltip(wxWindow *control,const std::string &key,const std::string &fallback) {
        bindings_.push_back([control,key,fallback](const EditorSettings &settings) {
            control->SetToolTip(W(nativeMiscString(settings,key,fallback)));
        });
    }
    void misc(wxWindow *control,const std::string &key) {
        const auto original=U(control->GetLabel());
        bindings_.push_back([control,key,original](const EditorSettings &settings) {
            control->SetLabel(W(nativeMiscString(settings,key,original))); control->InvalidateBestSize();
        });
    }
    void listColumn(wxListCtrl *control,int column,const std::string &path,const std::string &name = "name") {
        wxListItem item; item.SetMask(wxLIST_MASK_TEXT);
        if (!control->GetColumn(column,item)) return;
        const auto original = U(item.GetText());
        bindings_.push_back([control,column,path,name,original](const EditorSettings &settings) {
            wxListItem item; item.SetMask(wxLIST_MASK_TEXT);
            item.SetText(W(dialogAttribute(settings,path,name,original))); control->SetColumn(column,item);
        });
    }
    void attribute(wxWindow *control,const std::string &path,const std::string &name = "name") {
        const auto original = U(control->GetLabel());
        bindings_.push_back([control,path,name,original](const EditorSettings &settings) {
            control->SetLabel(W(dialogAttribute(settings,path,name,original))); control->InvalidateBestSize();
        });
    }
    void radioChoices(wxRadioBox *choice,const std::string &path,const std::vector<int> &ids) {
        if (choice->GetCount() != ids.size()) return;
        std::vector<std::string> original;
        for (unsigned i = 0;i < choice->GetCount();++i) original.push_back(U(choice->GetString(i)));
        bindings_.push_back([choice,path,ids,original](const EditorSettings &settings) {
            const auto selection = choice->GetSelection();
            for (size_t i = 0;i < ids.size();++i) choice->SetString(i,W(dialogItem(settings,path,ids[i],original[i])));
            choice->SetSelection(selection); choice->InvalidateBestSize();
        });
    }
    void label(wxWindow *control,const std::string &path,int id) {
        const auto original = U(control->GetLabel());
        bindings_.push_back([control,path,id,original](const EditorSettings &settings) {
            control->SetLabel(W(dialogItem(settings,path,id,original))); control->InvalidateBestSize();
        });
    }
    void title(wxTopLevelWindow *window,const std::string &path,const std::string &attribute = "title") {
        const auto original = U(window->GetTitle());
        bindings_.push_back([window,path,attribute,original](const EditorSettings &settings) {
            window->SetTitle(W(dialogAttribute(settings,path,attribute,original)));
        });
    }
    void page(wxBookCtrlBase *book,size_t index,const std::string &path,const std::string &attribute = "title") {
        const auto original = U(book->GetPageText(index));
        bindings_.push_back([book,index,path,attribute,original](const EditorSettings &settings) {
            book->SetPageText(index,W(dialogAttribute(settings,path,attribute,original)));
        });
    }
    void choices(wxChoice *choice,const std::string &path,const std::vector<int> &ids) {
        if (choice->GetCount() != ids.size()) return;
        std::vector<std::string> original;
        for (unsigned i = 0;i < choice->GetCount();++i) original.push_back(U(choice->GetString(i)));
        bindings_.push_back([choice,path,ids,original](const EditorSettings &settings) {
            const auto selection = choice->GetSelection();
            for (size_t i = 0;i < ids.size();++i)
                choice->SetString(i,W(ids[i] < 0 ? original[i] : dialogItem(settings,path,ids[i],original[i])));
            choice->SetSelection(selection); choice->InvalidateBestSize();
        });
    }
    void combo(wxChoice *choice,const std::string &path,int id,const std::vector<size_t> &order = {}) {
        std::vector<std::string> original;
        for (unsigned i = 0;i < choice->GetCount();++i) original.push_back(U(choice->GetString(i)));
        bindings_.push_back([choice,path,id,order,original](const EditorSettings &settings) {
            auto values = original;
            if (const auto *translation = dialogTranslation(settings,path)) {
                const auto found = translation->combos.find(id);
                if (found != translation->combos.end() && found->second.size() == original.size() &&
                    (order.empty() || order.size() == original.size())) {
                    for (size_t i = 0;i < original.size();++i) {
                        const size_t index = order.empty() ? i : order[i];
                        if (index < found->second.size()) values[i] = found->second[index];
                    }
                }
            }
            const int selection = choice->GetSelection();
            for (size_t i = 0;i < values.size();++i) choice->SetString(i,W(values[i]));
            choice->SetSelection(selection); choice->InvalidateBestSize();
        });
    }
    void apply(wxWindow *window,const EditorSettings &settings) const {
        if (boundWindow_ != window) {
            boundWindow_ = window;
            window->Bind(InterfaceLanguageChanged,[this,window](wxCommandEvent &event) {
                apply(window,*static_cast<const EditorSettings *>(event.GetClientData()));
                event.Skip();
            });
        }
        font_.apply(window,settings);
        window->SetLayoutDirection(nativeInterfaceRightToLeft(settings) ? wxLayout_RightToLeft : wxLayout_LeftToRight);
        for (const auto &binding : bindings_) binding(settings);
        if (auto *layout = dynamic_cast<LanguageLayout *>(window)) layout->ApplyInterfaceText(settings);
        std::function<void(wxWindow *)> layout = [&](wxWindow *control) {
            for (auto *child : control->GetChildren()) layout(child);
            control->Layout();
        };
        layout(window);
    }
};

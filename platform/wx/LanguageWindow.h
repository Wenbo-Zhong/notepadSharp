#pragma once
#include <wx/wx.h>
#include "InterfaceText.h"
#include "AppleDesign.h"
#include <wx/listctrl.h>
#include <wx/weakref.h>
#include <algorithm>
#include <memory>
#include <vector>

// Cocoa wxWindow does not implement SetLayoutDirection. Mirror the geometry
// produced by sizers there, leaving native text direction to each editor.
class LanguageLayout {
public:
    virtual ~LanguageLayout() = default;
    virtual void ApplyInterfaceText(const EditorSettings &) {}
    virtual const EditorSettings *InterfaceSettings() const { return nullptr; }
};

inline wxLayoutDirection interfaceLayoutDirection(const wxWindow *window) {
    // Native containers and editors may report a different text direction.
    for (auto *ancestor=window;ancestor;ancestor=ancestor->GetParent())
        if (dynamic_cast<const LanguageLayout *>(ancestor)) return ancestor->GetLayoutDirection();
    return window ? window->GetLayoutDirection() : wxLayout_LeftToRight;
}

template<class Base>
class LanguageWindow : public Base, public LanguageLayout {
public:
    using Base::Base;
    wxString Translate(const wxString &source) const {
        const auto *settings = InterfaceSettings();
        return settings ? wxString::FromUTF8(interfaceText(*settings,std::string(source.utf8_string()))) : source;
    }
    wxString FormatText(const std::string &source,const std::map<std::string,std::string> &values) const {
        const auto *settings = InterfaceSettings();
        return wxString::FromUTF8(interfaceFormat(settings ? *settings : EditorSettings{},source,values));
    }
    const EditorSettings *InterfaceSettings() const override {
        if (interfaceSettings_) return interfaceSettings_.get();
        for (auto *p = this->GetParent();p;p=p->GetParent())
            if (auto *layout = dynamic_cast<LanguageLayout *>(p))
                if (const auto *settings = layout->InterfaceSettings()) return settings;
        return nullptr;
    }
    void ApplyInterfaceText(const EditorSettings &settings) override {
        interfaceLabels_.erase(std::remove_if(interfaceLabels_.begin(),interfaceLabels_.end(),
            [](const Label &label) { return !label.window; }),interfaceLabels_.end());
        interfaceSettings_ = std::make_shared<EditorSettings>(settings);
        translateControls(this,settings);
        interfaceDesign_.apply(this,&settings);
    }
private:
    struct Label { wxWeakRef<wxWindow> window; wxString source,last; int column = -1; bool title = false; };
    std::vector<Label> interfaceLabels_;
    std::shared_ptr<EditorSettings> interfaceSettings_;
    AppleDesign interfaceDesign_;
    void translateControls(wxWindow *window,const EditorSettings &settings) {
        auto translate = [&](wxWindow *control,wxString current,int column,bool title) {
            auto found = std::find_if(interfaceLabels_.begin(),interfaceLabels_.end(),[&](const Label &label) {
                return label.window == control && label.column == column && label.title == title;
            });
            if (found == interfaceLabels_.end()) {
                interfaceLabels_.push_back({control,current,current,column,title}); found = std::prev(interfaceLabels_.end());
            } else if (current != found->last) found->source = current;
            const auto text = wxString::FromUTF8(interfaceText(settings,std::string(found->source.utf8_string())));
            found->last = text;
            if (text == current) return;
            if (title) static_cast<wxTopLevelWindow *>(control)->SetTitle(text);
            else if (column >= 0) {
                wxListItem item; item.SetMask(wxLIST_MASK_TEXT); item.SetText(text);
                static_cast<wxListCtrl *>(control)->SetColumn(column,item);
            } else if (column == -2) control->SetToolTip(text);
            else if (column <= -3) {
                if (auto *choice = dynamic_cast<wxChoice *>(control)) choice->SetString(-column-3,text);
                else if (auto *radio = dynamic_cast<wxRadioBox *>(control)) radio->SetString(-column-3,text);
            } else control->SetLabel(text);
        };
        if (auto *top = dynamic_cast<wxTopLevelWindow *>(window)) translate(top,top->GetTitle(),-1,true);
        if (dynamic_cast<wxButton *>(window) || dynamic_cast<wxStaticText *>(window) ||
            dynamic_cast<wxCheckBox *>(window) || dynamic_cast<wxStaticBox *>(window) ||
            dynamic_cast<wxRadioButton *>(window)) translate(window,window->GetLabel(),-1,false);
        if (auto *list = dynamic_cast<wxListCtrl *>(window))
            for (int i=0;i<list->GetColumnCount();++i) {
                wxListItem item; item.SetMask(wxLIST_MASK_TEXT);
                if (list->GetColumn(i,item)) translate(list,item.GetText(),i,false);
            }
        if (auto *choice = dynamic_cast<wxChoice *>(window))
            for (unsigned i=0;i<choice->GetCount();++i) translate(choice,choice->GetString(i),-static_cast<int>(i)-3,false);
        if (auto *radio = dynamic_cast<wxRadioBox *>(window))
            for (unsigned i=0;i<radio->GetCount();++i) translate(radio,radio->GetString(i),-static_cast<int>(i)-3,false);
        if (window->GetToolTip()) translate(window,window->GetToolTipText(),-2,false);
        for (auto *child : window->GetChildren()) {
            if (child->IsTopLevel()) continue;
            translateControls(child,settings);
        }
    }
#ifdef __WXMSW__
    // Native message and file dialogs have no HWND before ShowModal. wxMSW
    // renders these dialogs using the owner's direction, and the modal hook
    // needs to be able to query their requested direction before creation.
    wxLayoutDirection requestedDirection_ = wxLayout_Default;
    void syncLayoutDirection() {
        if (!this->GetHandle()) return;
        const auto direction = requestedDirection_ == wxLayout_Default
            ? interfaceLayoutDirection(this->GetParent()) : requestedDirection_;
        if (direction != wxLayout_Default && Base::GetLayoutDirection() != direction)
            Base::SetLayoutDirection(direction);
    }
public:
    wxLayoutDirection GetLayoutDirection() const override {
        if (this->GetHandle()) return Base::GetLayoutDirection();
        if (requestedDirection_ != wxLayout_Default) return requestedDirection_;
        return interfaceLayoutDirection(this->GetParent());
    }
    void SetLayoutDirection(wxLayoutDirection direction) override {
        requestedDirection_ = direction;
        syncLayoutDirection();
    }
#endif
public:
#ifdef __WXOSX_COCOA__
    wxLayoutDirection GetLayoutDirection() const override {
        if (direction_ != wxLayout_Default) return direction_;
        return interfaceLayoutDirection(this->GetParent());
    }
    void SetLayoutDirection(wxLayoutDirection direction) override {
        direction_ = direction;
        Layout();
    }
    wxCoord AdjustForLayoutDirection(wxCoord x,wxCoord,wxCoord) const override {
        // Horizontal box sizers otherwise mirror a second time, while grid
        // sizers do not mirror at all. Apply both consistently after layout.
        return x;
    }
    bool Layout() override {
        if (layingOut_) return Base::Layout();
        layingOut_ = true;
        interfaceDesign_.apply(this,InterfaceSettings());
        if (const auto *settings = InterfaceSettings()) translateControls(this,*settings);
        const bool result = Base::Layout();
        layoutChildren(this,GetLayoutDirection() == wxLayout_RightToLeft);
        layingOut_ = false;
        return result;
    }
private:
    wxLayoutDirection direction_ = wxLayout_Default;
    bool layingOut_ = false;
    static void layoutChildren(wxWindow *window,bool rtl) {
        for (auto *child : window->GetChildren()) {
            if (child->IsTopLevel()) continue;
            if (dynamic_cast<LanguageLayout *>(child)) {
                child->Layout();
            } else {
                child->Layout();
                layoutChildren(child,rtl);
            }
        }
        if (!rtl || !window->GetSizer()) return;
        const int width = window->GetClientSize().x;
        for (auto *child : window->GetChildren()) {
            if (child->IsTopLevel() || !child->GetContainingSizer()) continue;
            const auto position = child->GetPosition();
            child->Move(width-position.x-child->GetSize().x,position.y);
        }
    }
#endif
#ifndef __WXOSX_COCOA__
    bool Layout() override {
#ifdef __WXMSW__
        // wxMSW copies the owner's RTL style only at creation. A native
        // container may still have its old style after a language change.
        if (this->IsTopLevel() && this->GetParent() && requestedDirection_ == wxLayout_Default)
            syncLayoutDirection();
#endif
        interfaceDesign_.apply(this,InterfaceSettings());
        if (const auto *settings = InterfaceSettings()) translateControls(this,*settings);
        return Base::Layout();
    }
#endif
};

using LanguageDialog = LanguageWindow<wxDialog>;
using LanguageFrame = LanguageWindow<wxFrame>;
using LanguagePanel = LanguageWindow<wxPanel>;

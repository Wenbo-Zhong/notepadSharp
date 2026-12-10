#pragma once
#include <wx/wx.h>

// Cocoa wxWindow does not implement SetLayoutDirection. Mirror the geometry
// produced by sizers there, leaving native text direction to each editor.
class LanguageLayout {
public:
    virtual ~LanguageLayout() = default;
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
};

using LanguageDialog = LanguageWindow<wxDialog>;
using LanguageFrame = LanguageWindow<wxFrame>;
using LanguagePanel = LanguageWindow<wxPanel>;

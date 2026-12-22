#pragma once
#include "AppleDesign.h"
#include <wx/aui/dockart.h>

class EditorDockArt final : public wxAuiDefaultDockArt {
    std::string theme_;
    ApplePalette palette() const {
        EditorSettings settings; settings.theme = theme_;
        return ApplePalette::current(&settings);
    }
public:
    EditorDockArt(const EditorSettings &settings,wxWindow &window) : theme_(settings.theme) {
        SetMetric(wxAUI_DOCKART_CAPTION_SIZE,window.FromDIP(30));
        SetMetric(wxAUI_DOCKART_PANE_BORDER_SIZE,1);
        SetMetric(wxAUI_DOCKART_SASH_SIZE,window.FromDIP(5));
        SetMetric(wxAUI_DOCKART_GRADIENT_TYPE,wxAUI_GRADIENT_NONE);
        SetFont(wxAUI_DOCKART_CAPTION_FONT,wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT));
        UpdateColoursFromSystem();
    }
    wxAuiDockArt *Clone() override { return new EditorDockArt(*this); }
    void UpdateColoursFromSystem() override {
        wxAuiDefaultDockArt::UpdateColoursFromSystem();
        const auto colours = palette();
        for (int role : {wxAUI_DOCKART_BACKGROUND_COLOUR,wxAUI_DOCKART_ACTIVE_CAPTION_COLOUR,
            wxAUI_DOCKART_INACTIVE_CAPTION_COLOUR}) SetColour(role,colours.surface);
        for (int role : {wxAUI_DOCKART_BORDER_COLOUR,wxAUI_DOCKART_SASH_COLOUR})
            SetColour(role,colours.separator);
        for (int role : {wxAUI_DOCKART_ACTIVE_CAPTION_TEXT_COLOUR,wxAUI_DOCKART_INACTIVE_CAPTION_TEXT_COLOUR})
            SetColour(role,colours.text);
    }
    void DrawBackground(wxDC &dc,wxWindow *,int,const wxRect &rect) override {
        dc.SetPen(*wxTRANSPARENT_PEN); dc.SetBrush(wxBrush(palette().surface));
        dc.DrawRectangle(rect);
    }
};

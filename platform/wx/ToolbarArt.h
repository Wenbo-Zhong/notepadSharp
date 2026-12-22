#pragma once
#include "AppleDesign.h"
#include <wx/aui/auibar.h>

class EditorToolbarArt final : public wxAuiGenericToolBarArt {
public:
    explicit EditorToolbarArt(const std::string &theme) {
        EditorSettings settings; settings.theme = theme;
        palette_ = ApplePalette::current(&settings);
        dark_ = palette_.dark; background_ = palette_.surface; foreground_ = palette_.text;
    }
    wxAuiToolBarArt *Clone() override { return new EditorToolbarArt(*this); }
    void DrawBackground(wxDC &dc,wxWindow *wnd,const wxRect &rect) override { DrawPlainBackground(dc,wnd,rect); }
    void DrawPlainBackground(wxDC &dc,wxWindow *,const wxRect &rect) override {
        dc.SetPen(*wxTRANSPARENT_PEN); dc.SetBrush(wxBrush(background_)); dc.DrawRectangle(rect);
        dc.SetPen(wxPen(palette_.separator)); dc.DrawLine(rect.x,rect.GetBottom(),rect.GetRight(),rect.GetBottom());
    }
    void DrawButton(wxDC &dc,wxWindow *wnd,const wxAuiToolBarItem &item,const wxRect &rect) override {
        drawState(dc,wnd,rect,item.GetState());
        const auto bitmap = item.GetCurrentBitmapFor(wnd);
        const bool text = (GetFlags() & wxAUI_TB_TEXT) != 0;
        dc.SetFont(GetFont());
        const auto textSize = text ? dc.GetTextExtent(item.GetLabel()) : wxSize(0,0);
        const int width = bitmap.IsOk() ? bitmap.GetLogicalWidth() : 0;
        const int height = bitmap.IsOk() ? bitmap.GetLogicalHeight() : 0;
        const int top = rect.y+(rect.height-height-textSize.y)/2;
        if (bitmap.IsOk()) dc.DrawBitmap(bitmap,rect.x+(rect.width-width)/2,top,true);
        if (text) {
            dc.SetTextForeground(item.GetState() & wxAUI_BUTTON_STATE_DISABLED ?
                (dark_ ? wxColour(128,128,128) : wxColour(109,109,109)) : foreground_);
            dc.DrawText(item.GetLabel(),rect.x+(rect.width-textSize.x)/2,top+height);
        }
    }
    void DrawSeparator(wxDC &dc,wxWindow *wnd,const wxRect &rect) override {
        dc.SetPen(wxPen(palette_.separator));
        const int margin = wnd->FromDIP(10);
        dc.DrawLine(rect.x+rect.width/2,rect.y+margin,rect.x+rect.width/2,rect.GetBottom()-margin);
    }
    void DrawOverflowButton(wxDC &dc,wxWindow *wnd,const wxRect &rect,int state) override {
        drawState(dc,wnd,rect,state);
        dc.SetPen(wxPen(foreground_)); const wxPoint centre(rect.x+rect.width/2,rect.y+rect.height/2);
        const int step = std::max(1,wnd->FromDIP(2));
        for (int n : {-1,1}) {
            const int x = centre.x+n*step;
            dc.DrawLine(x-step,centre.y-step,x,centre.y);
            dc.DrawLine(x,centre.y,x-step,centre.y+step);
        }
    }
private:
    bool dark_;
    ApplePalette palette_;
    wxColour background_,foreground_;
    void drawState(wxDC &dc,wxWindow *window,const wxRect &rect,int state) const {
        if (state & wxAUI_BUTTON_STATE_DISABLED ||
            !(state & (wxAUI_BUTTON_STATE_HOVER|wxAUI_BUTTON_STATE_PRESSED|wxAUI_BUTTON_STATE_CHECKED))) return;
        const bool checked = state & (wxAUI_BUTTON_STATE_PRESSED|wxAUI_BUTTON_STATE_CHECKED);
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(wxBrush(checked ? palette_.selection : dark_ ? wxColour(48,48,52) : wxColour(232,232,236)));
        auto shape = rect; shape.Deflate(window->FromDIP(2));
        dc.DrawRoundedRectangle(shape,window->FromDIP(6));
    }
};

#pragma once
#include "DiskOverview.h"
#include <wx/dcbuffer.h>

class DiskOverviewPanel final : public wxPanel {
public:
    DiskOverviewPanel(wxWindow *parent,std::function<void(double)> jump)
        : wxPanel(parent), jump_(std::move(jump)) {
        SetMinSize(wxSize(112,-1)); SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetToolTip("全文地图：点击或拖动跳转到对应位置");
        Bind(wxEVT_PAINT,[this](wxPaintEvent &) { paint(); });
        Bind(wxEVT_LEFT_DOWN,[this](wxMouseEvent &e) { CaptureMouse(); move(e.GetY()); });
        Bind(wxEVT_MOTION,[this](wxMouseEvent &e) { if (HasCapture() && e.LeftIsDown()) move(e.GetY()); });
        Bind(wxEVT_LEFT_UP,[this](wxMouseEvent &e) { if (HasCapture()) ReleaseMouse(); move(e.GetY()); });
        Bind(wxEVT_MOUSE_CAPTURE_LOST,[](wxMouseCaptureLostEvent &) {});
    }
    void setSource(std::shared_ptr<const DiskOverview> source) { source_ = std::move(source); raster_ = wxBitmap{}; Refresh(); }
    const std::shared_ptr<const DiskOverview> &source() const { return source_; }
    void viewport(double first,double last) {
        if (first_ == first && last_ == last) return;
        first_ = first; last_ = last; Refresh();
    }
private:
    std::function<void(double)> jump_;
    std::shared_ptr<const DiskOverview> source_;
    wxBitmap raster_;
    double first_ = 0,last_ = 0;
    void move(int y) { jump_(std::clamp(double(y)/std::max(1,GetClientSize().y-1),0.,1.)); }
    void paint() {
        wxAutoBufferedPaintDC dc(this);
        dc.SetBackground(wxBrush(GetBackgroundColour())); dc.Clear();
        const auto size = GetClientSize();
        if (source_ && (!raster_.IsOk() || raster_.GetSize() != size) && size.x > 0 && size.y > 0) {
            wxImage image(DiskOverview::Columns,DiskOverview::Rows);
            const auto background = GetBackgroundColour();
            const wxColour colours[] = {background,wxColour(72,115,155),wxColour(131,104,163),wxColour(82,141,125)};
            auto *data = image.GetData();
            for (size_t i = 0;i < source_->pixels.size();++i) {
                const auto &c = colours[source_->pixels[i]];
                data[i*3] = c.Red(); data[i*3+1] = c.Green(); data[i*3+2] = c.Blue();
            }
            raster_ = wxBitmap(image.Scale(size.x,size.y,wxIMAGE_QUALITY_HIGH));
        }
        if (raster_.IsOk()) dc.DrawBitmap(raster_,0,0);
        dc.SetPen(wxPen(wxColour(54,127,203),2));
        dc.SetBrush(*wxTRANSPARENT_BRUSH);
        const int y = static_cast<int>(first_*size.y);
        dc.DrawRectangle(1,y,std::max(1,size.x-2),std::max(4,static_cast<int>((last_-first_)*size.y)));
    }
};

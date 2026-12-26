#pragma once
#include <wx/gdicmn.h>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

namespace SearchWindowPosition {
// Validate the four config.xml edges before subtracting, including for monitors
// to the left of or above the primary display.
inline wxRect fromEdges(int left,int top,int right,int bottom) {
    for (int value : {left,top,right,bottom})
        if (value < -1048576 || value > 1048576) return {};
    if (left >= right || top >= bottom) return {};
    return {left,top,right-left,bottom-top};
}

// As in Notepad++ StaticDialog::getViewablePositionRect, allow a window to
// straddle displays if enough of its title bar can be grabbed. A disconnected
// display falls back to the nearest work area, excluding docks and taskbars.
inline wxRect viewable(wxRect saved,wxSize minimum,int caption,const std::vector<wxRect> &areas) {
    const wxRect *best = nullptr;
    int64_t distance = std::numeric_limits<int64_t>::max(),overlap = 0;
    for (const auto &area : areas) {
        if (area.IsEmpty()) continue;
        const int64_t dx = std::max({0,area.x-saved.x-saved.width,saved.x-area.x-area.width});
        const int64_t dy = std::max({0,area.y-saved.y-saved.height,saved.y-area.y-area.height});
        const auto intersection = area.Intersect(saved);
        const int64_t common = int64_t(intersection.width)*intersection.height;
        const int64_t d = dx*dx+dy*dy;
        if (d < distance || (d == distance && common > overlap)) {
            best = &area; distance = d; overlap = common;
        }
    }
    if (!best) return {};
    saved.width = std::max(minimum.x,std::min(saved.width,best->width));
    saved.height = minimum.y;
    if (saved.y < best->y || saved.y+caption > best->y+best->height ||
        saved.x+saved.width <= best->x+2*caption || saved.x+2*caption >= best->x+best->width) {
        saved.x = best->x+std::max(0,(best->width-saved.width)/2);
        saved.y = best->y+std::max(0,(best->height-saved.height)/2);
    }
    return saved;
}
}

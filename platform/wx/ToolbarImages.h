#pragma once
#include "Toolbar.h"
#include "Settings.h"
#include "AtomicFile.h"
#include <wx/image.h>
#include <wx/settings.h>
#include <wx/imagbmp.h>
#include <wx/imagpng.h>
#include <wx/mstream.h>
#include <filesystem>
#include <limits>

namespace ToolbarImages {
inline wxImage decode(std::string_view bytes,bool bitmap,int pixels) {
    if (!wxImage::FindHandler(wxBITMAP_TYPE_ICO)) wxImage::AddHandler(new wxICOHandler);
    if (!wxImage::FindHandler(wxBITMAP_TYPE_BMP)) wxImage::AddHandler(new wxBMPHandler);
    if (!wxImage::FindHandler(wxBITMAP_TYPE_PNG)) wxImage::AddHandler(new wxPNGHandler);
    int index = -1;
    if (!bitmap && bytes.size() >= 6) {
        const auto *data = reinterpret_cast<const unsigned char *>(bytes.data());
        const unsigned count = data[4]+256*data[5];
        int best = std::numeric_limits<int>::max();
        if (count <= (bytes.size()-6)/16) for (unsigned n = 0;n < count;++n) {
            const unsigned char *entry = data+6+16*n;
            const int size = entry[0] ? entry[0] : 256;
            // Prefer exact pixels, then downsampling a larger image, then upsampling.
            const int score = (size >= pixels ? size-pixels : 10000+pixels-size)*256-
                int(entry[6]+256*entry[7]);
            if (score < best) { best = score; index = int(n); }
        }
    }
    wxMemoryInputStream input(bytes.data(),bytes.size());
    wxImage image;
    if (!image.LoadFile(input,bitmap ? wxBITMAP_TYPE_BMP : wxBITMAP_TYPE_ICO,index)) return {};
    if (bitmap && !image.HasAlpha() && !image.HasMask())
        image.SetMaskColour(192,192,192); // Original standard toolbar face colour.
    if (image.GetWidth() != pixels || image.GetHeight() != pixels)
        image = image.Scale(pixels,pixels,bitmap ? wxIMAGE_QUALITY_NEAREST : wxIMAGE_QUALITY_HIGH);
    return image;
}
inline wxBitmap load(const ToolbarButton &button,const EditorSettings &settings,bool disabled,
    int pixels,double scale,std::string &error) {
    const bool standard = settings.toolbarStyle == 0;
    const bool filled = settings.toolbarStyle == 3 || settings.toolbarStyle == 4;
    const bool dark = wxSystemSettings::GetAppearance().IsDark();
    const size_t variant = standard ? 8 : (dark ? 4 : 0)+(filled ? 2 : 0)+(disabled ? 1 : 0);
    wxImage image;
    if (!standard && !settings.toolbarIconDirectory.empty() && (!disabled || button.customDisabled)) {
        const auto path = std::filesystem::u8path(settings.toolbarIconDirectory)/
            (std::string(button.customName)+(disabled ? "_disabled.ico" : ".ico"));
        std::error_code ec;
        if (std::filesystem::is_regular_file(path,ec)) {
            std::string bytes;
            if (readFileBounded(path.u8string(),ResourceLimits::mib(settings.resources.themeMiB),bytes,error))
                image = decode(bytes,false,pixels);
            if (!image.IsOk() && error.empty()) error = "无法读取工具栏图标："+path.u8string();
        }
    }
    if (!image.IsOk()) image = decode(bundledToolbarAsset(button.resources[variant]),standard,pixels);
    if (!image.IsOk()) { error = "内置工具栏图标无效："+std::string(button.resources[variant]); return {}; }
    if (standard && disabled) image = image.ConvertToDisabled();
    wxBitmap result(image);
    result.SetScaleFactor(scale);
    return result;
}
}

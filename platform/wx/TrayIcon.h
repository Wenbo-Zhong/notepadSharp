#pragma once

#if defined(__WXMSW__) && wxUSE_TASKBARICON
#include <wx/artprov.h>
#include <wx/bmpbndl.h>
#include <wx/log.h>
#include <wx/menu.h>
#include <wx/taskbar.h>
#include <functional>

namespace notepadsharp::wxui {

class TrayIcon final : public wxTaskBarIcon {
public:
    enum class Action { Restore, New, NewAndPaste, Open, Disable, Exit };
    explicit TrayIcon(std::function<void(Action)> invoke) : invoke_(std::move(invoke)) {
#if wxUSE_SVG
        icon_ = wxBitmapBundle::FromSVG(
            R"(<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" viewBox="0 0 16 16">
                <rect x="1" y="1" width="14" height="14" rx="3" fill="#1666B1"/>
                <path d="M6 3L5 13M11 3L10 13M3 6H13M3 10H13" stroke="#FFFFFF" stroke-width="1.6" stroke-linecap="round"/>
            </svg>)",wxSize(16,16));
#endif
        if (!icon_.IsOk()) icon_ = wxBitmapBundle::FromBitmap(
            wxArtProvider::GetBitmap(wxART_NORMAL_FILE,wxART_OTHER,wxSize(16,16)));
        Bind(wxEVT_TASKBAR_LEFT_DCLICK,[this](wxTaskBarIconEvent &) { invoke_(Action::Restore); });
    }

    bool ensureInstalled() {
        wxLogNull suppressShellErrors;
        return icon_.IsOk() && SetIcon(icon_,"NotepadSharp") && IsIconInstalled();
    }

private:
    wxMenu *CreatePopupMenu() override {
        auto *menu = new wxMenu();
        const auto add = [&](const wxString &label,Action action) {
            auto *item = menu->Append(wxID_ANY,label);
            menu->Bind(wxEVT_MENU,[this,action](wxCommandEvent &) { invoke_(action); },item->GetId());
        };
        add("恢复窗口",Action::Restore);
        menu->AppendSeparator();
        add("新建",Action::New);
        add("新建并粘贴",Action::NewAndPaste);
        add("打开文件…",Action::Open);
        menu->AppendSeparator();
        add("退出托盘模式",Action::Disable);
        add("退出 NotepadSharp",Action::Exit);
        return menu;
    }

    wxBitmapBundle icon_;
    std::function<void(Action)> invoke_;
};
} // namespace notepadsharp::wxui
#endif

#pragma once
#include "NppMenus.h"
#include "NppCommands.h"
#include <wx/menu.h>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>

// Consume the application's command menus, preserving their native item kinds,
// accelerators and extra actions, and place shared commands in the source layout.
inline wxMenuBar *arrangeOriginalMenus(wxMenuBar *source,wxMenu *recent,
    std::vector<int> &identities,std::map<int,std::string> &submenuKeys,
    const std::function<int(int)> &resolveMessage) {
    std::vector<std::unique_ptr<wxMenu>> originals;
    while (source->GetMenuCount()) originals.emplace_back(source->Remove(0));
    delete source;
    auto *bar = new wxMenuBar;
    std::map<int,wxMenu *> targets;
    std::set<int> placed;
    const auto take = [&](int command) -> wxMenuItem * {
        for (const auto &menu : originals) {
            wxMenu *owner = nullptr;
            if (auto *item = menu->FindItem(command,&owner)) return owner->Remove(item);
        }
        return nullptr;
    };
    const auto separator = [](wxMenu *menu) {
        const auto count = menu->GetMenuItemCount();
        if (count && !menu->FindItemByPosition(count-1)->IsSeparator()) menu->AppendSeparator();
    };
    const auto trim = [](wxMenu *menu) {
        while (menu->GetMenuItemCount() && menu->FindItemByPosition(menu->GetMenuItemCount()-1)->IsSeparator())
            menu->Destroy(menu->FindItemByPosition(menu->GetMenuItemCount()-1));
    };
    size_t index = 0;
    std::function<void(wxMenu *,int)> append = [&](wxMenu *menu,int depth) {
        while (index < std::size(nppMenuLayout) && nppMenuLayout[index].depth == depth) {
            const auto entry = nppMenuLayout[index++];
            if (entry.originalCommand == -1) {
                auto child = std::make_unique<wxMenu>();
                append(child.get(),depth+1);
                if (child->GetMenuItemCount()) {
                    auto *item = menu->AppendSubMenu(child.release(),wxString::FromUTF8(entry.label));
                    if (*entry.key) submenuKeys[item->GetId()] = entry.key;
                }
            } else if (!entry.originalCommand) separator(menu);
            else {
                // This resource item is replaced by the live window list.
                if (entry.originalCommand == 11020) continue;
                int command = nppCommandId(entry.originalCommand);
                if (!command && nppEditorMessage(entry.originalCommand)) command = resolveMessage(entry.originalCommand);
                if (!command || !placed.insert(command).second) continue;
                auto *item = take(command);
                auto label = wxString::FromUTF8(entry.label);
                if (item) {
                    const auto old = item->GetItemLabel();
                    if (old.Contains("\t")) label += "\t"+old.AfterFirst('\t');
                    item->SetItemLabel(label); item->SetMenu(menu); menu->Append(item);
                } else menu->Append(command,label);
            }
        }
        trim(menu);
    };
    while (index < std::size(nppMenuLayout)) {
        const auto entry = nppMenuLayout[index++];
        const int identity = nppMenuIdentity(entry.key);
        if (entry.depth || entry.originalCommand != -1 || identity < 0) {
            while (index < std::size(nppMenuLayout) && nppMenuLayout[index].depth) ++index;
            continue;
        }
        auto *menu = new wxMenu;
        append(menu,1);
        bar->Append(menu,wxString::FromUTF8(entry.label));
        targets[identity] = menu; identities.push_back(identity);
    }
    std::function<void(wxMenu *)> prune = [&](wxMenu *menu) {
        bool lastSeparator = true;
        for (size_t n = 0;n < menu->GetMenuItemCount();) {
            auto *item = menu->FindItemByPosition(n);
            if (auto *child = item->GetSubMenu()) {
                prune(child);
                if (!child->GetMenuItemCount() && child != recent) { menu->Destroy(item); continue; }
            } else if ((!item->IsSeparator() && placed.count(item->GetId())) ||
                (item->IsSeparator() && lastSeparator)) { menu->Destroy(item); continue; }
            lastSeparator = item->IsSeparator(); ++n;
        }
        trim(menu);
    };
    // Map the former top-level registries to their canonical destination.
    const int destinations[] = {0,1,2,3,10,5,6,4,8};
    const std::map<wxString,int> extraGroups = {{"会话与文件",0},{"编码",9},{"搜索结果",2},
        {"文本处理",1},{"书签与折叠",3},{"宏",11},{"代码补全",1},{"视图",3}};
    for (size_t n = 0;n < originals.size();++n) {
        auto *menu = originals[n].get(); prune(menu);
        if (n == 7) {
            if (menu->GetMenuItemCount()) {
                auto *item = targets.at(4)->AppendSubMenu(originals[n].release(),"字体");
                submenuKeys[item->GetId()] = "font";
            }
            continue;
        }
        while (menu->GetMenuItemCount()) {
            auto *item = menu->Remove(menu->FindItemByPosition(0));
            auto *target = targets.at(destinations[n]);
            if (n == 4 && item->IsSubMenu()) {
                const auto group = extraGroups.find(item->GetItemLabelText());
                if (group != extraGroups.end()) target = targets.at(group->second);
            }
            if (item->GetSubMenu() == recent) submenuKeys[item->GetId()] = "file-recentFiles";
            if (item->IsSeparator()) { delete item; separator(target); continue; }
            if (!item->IsSubMenu()) {
                if (!placed.insert(item->GetId()).second) { delete item; continue; }
            }
            item->SetMenu(target); target->Append(item);
        }
    }
    for (const auto &[identity,menu] : targets) trim(menu);
    return bar;
}

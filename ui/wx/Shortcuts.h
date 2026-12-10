#pragma once
#include "Settings.h"
#include "ShortcutCommand.h"
#include "NppMenus.h"
#include "DialogTranslations.h"
#include "Scintilla.h"
#include <wx/accel.h>
#include <wx/event.h>
#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <tuple>

struct EditorShortcutDefinition {
    unsigned message;
    int originalCommand;
    const char *label;
    std::vector<wxString> keys;
};
struct MenuShortcutDefinition {
    int originalCommand;
    std::vector<wxString> keys;
};
inline const std::vector<MenuShortcutDefinition> &originalMenuShortcuts() {
    static const std::vector<MenuShortcutDefinition> keys = {
#include "OriginalMenuShortcuts.inc"
    };
    return keys;
}
inline const std::vector<EditorShortcutDefinition> &originalEditorShortcuts() {
    static const std::vector<EditorShortcutDefinition> keys = {
#include "OriginalEditorShortcuts.inc"
    };
    return keys;
}
inline const ImportedShortcut *importedShortcut(const ShortcutCommand &command,const EditorSettings &s) {
    if (command.importedIndex < s.importedShortcuts.size()) return &s.importedShortcuts[command.importedIndex];
    const ImportedShortcut *aggregate = nullptr;
    for (const auto &binding : s.importedShortcuts)
        if ((binding.command && binding.command == command.id) ||
            (command.message && binding.message == command.message)) {
            if (binding.nth == command.nth) return &binding;
            if (binding.nth == -1) aggregate = &binding;
        }
    return aggregate;
}
inline std::vector<wxString> shortcutKeys(const ShortcutCommand &command,const EditorSettings &s) {
    if (const auto *binding = importedShortcut(command,s)) {
        std::vector<wxString> keys;
        if (command.menuSlots > 1 && binding->nth == -1) {
            if (static_cast<size_t>(command.nth) < binding->keys.size())
                keys.push_back(wxString::FromUTF8(binding->keys[command.nth]));
            return keys;
        }
        for (const auto &key : binding->keys) keys.push_back(wxString::FromUTF8(key));
        return keys;
    }
    const auto it = s.shortcuts.find(command.id);
    if (it != s.shortcuts.end() && command.nth <= 0) return {wxString::FromUTF8(it->second)};
    return command.defaultKeys.empty() ? std::vector<wxString>{command.defaultKey} : command.defaultKeys;
}
inline bool shortcutEntry(const wxString &key,int id,wxAcceleratorEntry &entry) {
    if (key.empty() || !entry.FromString(key)) return false;
    entry.Set(entry.GetFlags(),entry.GetKeyCode(),id);
    return true;
}
inline void assignShortcut(const ShortcutCommand &command,const wxString &key,EditorSettings &s) {
    const auto *current = importedShortcut(command,s);
    if (current && (command.menuSlots == 1 || current->nth == command.nth)) {
        auto &binding = s.importedShortcuts[static_cast<size_t>(current-s.importedShortcuts.data())];
        binding.keys = key.empty() ? std::vector<std::string>{} : std::vector<std::string>{std::string(key.utf8_string())};
    } else if (command.menuSlots > 1) {
        ImportedShortcut binding;
        binding.command = command.id; binding.nth = command.nth;
        if (!key.empty()) binding.keys = {std::string(key.utf8_string())};
        s.importedShortcuts.push_back(std::move(binding));
    }
    if (command.importedIndex == SIZE_MAX && command.nth <= 0)
        s.shortcuts[command.id] = std::string(key.utf8_string());
}
inline std::pair<int,size_t> shortcutPriority(const ShortcutCommand &command,const EditorSettings &s) {
    const auto *binding = importedShortcut(command,s);
    if (binding && !binding->macro.empty()) return {1,command.importedIndex};
    if (binding && !binding->tool.empty()) return {2,command.importedIndex};
    static const std::map<int,size_t> menuOrder = [] {
        const auto &definitions = originalMenuShortcuts();
        std::map<int,size_t> order;
        for (size_t n = 0;n < definitions.size();++n)
            if (const int id = nppMenuCommand(definitions[n].originalCommand)) order.emplace(id,n);
        return order;
    }();
    if (const auto it = menuOrder.find(command.id);it != menuOrder.end()) return {0,it->second};
    const auto message = binding && binding->message ? binding->message : command.message;
    const auto &editor = originalEditorShortcuts();
    for (size_t n = 0;n < editor.size();++n)
        if (message == editor[n].message || (editor[n].originalCommand &&
            command.id == nppMenuCommand(editor[n].originalCommand))) return {3,n};
    return {message ? 3 : 0,static_cast<size_t>(command.id)};
}
using ShortcutKey = std::pair<int,int>;
inline ShortcutKey shortcutKey(const wxAcceleratorEntry &entry) {
    return {entry.GetFlags(),entry.GetKeyCode()};
}
struct ShortcutMap {
    struct Binding { wxAcceleratorEntry entry; bool native; };
    std::map<ShortcutKey,Binding> bindings;
    std::set<ShortcutKey> retired;
};
inline ShortcutMap resolveShortcuts(const std::vector<ShortcutCommand> &commands,const EditorSettings &s) {
    std::vector<const ShortcutCommand *> order;
    for (const auto &command : commands) order.push_back(&command);
    std::stable_sort(order.begin(),order.end(),[&](const auto *a,const auto *b) {
        return shortcutPriority(*a,s) < shortcutPriority(*b,s);
    });
    ShortcutMap result;
    for (const auto *command : order) {
        const bool overridden = importedShortcut(*command,s) || (command->nth <= 0 && s.shortcuts.count(command->id));
        for (const auto &key : shortcutKeys(*command,s)) {
            wxAcceleratorEntry entry;
            if (shortcutEntry(key,command->id,entry))
                result.bindings.emplace(shortcutKey(entry),ShortcutMap::Binding{entry,command->nativeDefault && !overridden});
        }
        if (overridden) {
            auto keys = command->defaultKeys;
            keys.push_back(command->defaultKey);
            keys.insert(keys.end(),command->retiredKeys.begin(),command->retiredKeys.end());
            for (const auto &key : keys) {
                wxAcceleratorEntry entry;
                if (shortcutEntry(key,command->id,entry)) result.retired.insert(shortcutKey(entry));
            }
        }
    }
    return result;
}
inline bool shortcutInvalid(const std::vector<ShortcutCommand> &commands,const EditorSettings &s,wxString *invalid = nullptr) {
    for (const auto &command : commands) for (const auto &key : shortcutKeys(command,s)) {
        wxAcceleratorEntry entry;
        if (!key.empty() && !shortcutEntry(key,command.id,entry)) {
            if (invalid) *invalid = command.label+": "+key;
            return true;
        }
    }
    return false;
}
inline wxString shortcutConflictText(const std::vector<ShortcutCommand> &commands,const EditorSettings &s,int id = wxID_ANY) {
    std::map<ShortcutKey,const ShortcutCommand *> used;
    for (const auto &command : commands) for (const auto &key : shortcutKeys(command,s)) {
        wxAcceleratorEntry entry;
        if (!shortcutEntry(key,command.id,entry)) continue;
        const auto found = used.emplace(shortcutKey(entry),&command);
        if (!found.second && found.first->second->id != command.id &&
            (id == wxID_ANY || command.id == id || found.first->second->id == id))
            return wxString::FromUTF8(dialogItem(s,"ShortcutMapperSubDialg",5012,"发现快捷键冲突"))+
                " "+key+": "+found.first->second->label+" / "+command.label;
    }
    return {};
}
inline bool shortcutConflicts(const std::vector<ShortcutCommand> &commands,const EditorSettings &s) {
    return !shortcutConflictText(commands,s).empty();
}
inline bool routeEditorShortcut(const ShortcutMap &shortcuts,wxKeyEvent &event,const std::function<void(int)> &perform) {
    int flags = 0;
    if (event.ControlDown()) flags |= wxACCEL_CTRL;
    if (event.AltDown()) flags |= wxACCEL_ALT;
    if (event.ShiftDown()) flags |= wxACCEL_SHIFT;
#ifdef __WXOSX__
    if (event.RawControlDown()) flags |= wxACCEL_RAW_CTRL;
#endif
    const ShortcutKey key{flags,event.GetKeyCode()};
    if (const auto found = shortcuts.bindings.find(key);found != shortcuts.bindings.end()) {
        if (found->second.native) return false;
        perform(found->second.entry.GetCommand()); return true;
    }
    return shortcuts.retired.count(key) != 0;
}
inline wxString shortcutMenuLabel(const wxString &label,const wxString &key,int id,const ShortcutMap &shortcuts) {
    if (key.empty()) return label;
    wxAcceleratorEntry entry;
    if (shortcutEntry(key,id,entry)) {
        const auto found = shortcuts.bindings.find(shortcutKey(entry));
        if (found != shortcuts.bindings.end() && found->second.entry.GetCommand() == id)
            return label+"\t"+key;
    }
    // A native menu key equivalent must not dispatch a losing binding before
    // the frame's explicit accelerator table or the editor keyboard router.
    return label+" ("+key+")";
}
inline bool routeEditorShortcut(const std::vector<ShortcutCommand> &commands,const EditorSettings &s,
    wxKeyEvent &event,const std::function<void(int)> &perform) {
    return routeEditorShortcut(resolveShortcuts(commands,s),event,perform);
}

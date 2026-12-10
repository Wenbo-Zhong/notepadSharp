#pragma once
#include <wx/string.h>
#include <cstdint>
#include <utility>
#include <vector>

struct ShortcutCommand {
    int id = 0;
    wxString label, defaultKey;
    size_t importedIndex = SIZE_MAX;
    std::vector<wxString> retiredKeys;
    unsigned message = 0;
    std::vector<wxString> defaultKeys;
    bool nativeDefault = false;
    int nth = 0;
    size_t menuSlots = 1;
    ShortcutCommand() = default;
    ShortcutCommand(int command,wxString name,wxString key,size_t index = SIZE_MAX,std::vector<wxString> retired = {})
        : id(command),label(std::move(name)),defaultKey(std::move(key)),importedIndex(index),retiredKeys(std::move(retired)) {}
};

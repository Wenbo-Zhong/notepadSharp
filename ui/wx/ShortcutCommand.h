#pragma once
#include <wx/string.h>
#include <cstdint>
#include <vector>

struct ShortcutCommand {
    int id;
    wxString label, defaultKey;
    size_t importedIndex = SIZE_MAX;
    std::vector<wxString> retiredKeys;
};

#pragma once
#include "NppCommands.h"
#include <string>

inline constexpr int NppMenuMessageBase = 3100;
inline int nppMenuCommand(int64_t original) {
    if (const int command = nppCommandId(original)) return command;
    return nppEditorMessage(original) ? NppMenuMessageBase+int(original-42000) : 0;
}
// Persistent identities preserve the earlier settings format; display order is
// independent, and Settings/Tools now have distinct identities.
inline int nppMenuIdentity(const std::string &key) {
    static const char *keys[] = {"file","edit","search","view","settings","run","language",
        "font","Window","encoding","tools","macro","help"};
    for (int n = 0;n < int(sizeof(keys)/sizeof(*keys));++n) if (key == keys[n]) return n;
    return -1;
}
struct NppMenuEntry { int depth,originalCommand; const char *label,*key; };
inline constexpr NppMenuEntry nppMenuLayout[] = {
#include "OriginalMenuLayout.inc"
};

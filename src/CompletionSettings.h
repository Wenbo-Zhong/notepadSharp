#pragma once
#include <array>
#include <string>

struct CompletionSettings {
    int mode = 0,triggerLength = 2; // Both, API only, document words only.
    bool ignoreCase = false,ignoreNumbers = true,callTips = true;
    bool acceptEnter = true,acceptTab = true,tagClosing = false;
    std::array<bool,5> pairs{}; // (), [], {}, "", ''.
    std::array<std::pair<std::string,std::string>,3> customPairs{};
};

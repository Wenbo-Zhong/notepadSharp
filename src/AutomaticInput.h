#pragma once
#include "CompletionSettings.h"
#include "ResourceLimits.h"
#include <cstdint>
#include <functional>
#include <vector>
struct AutomaticInputState {
    struct Closing { intptr_t position; std::string text; };
    std::vector<Closing> closings;
    void modified(intptr_t position,intptr_t length,int flags);
};
bool insertAutomaticInput(const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &send,
    int character,const std::string &language,const CompletionSettings &settings,
    const ResourceLimits &limits,AutomaticInputState &state,std::string &error);

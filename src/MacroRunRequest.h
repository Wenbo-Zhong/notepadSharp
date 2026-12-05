#pragma once
#include <string>

struct MacroRunRequest {
    std::string name;
    int repetitions = 1;
    bool current = false,untilEnd = false;
};

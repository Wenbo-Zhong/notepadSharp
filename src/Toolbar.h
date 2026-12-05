#pragma once
#include <array>
#include <string_view>

struct ToolbarButton {
    int originalCommand;
    const char *customName;
    bool customDisabled;
    std::array<std::string_view,9> resources;
};
const std::array<ToolbarButton,41> &originalToolbar();
std::string_view bundledToolbarAsset(std::string_view name);

#include "Toolbar.h"
#include <map>
namespace {
#include "BundledToolbarData.h"
}
const std::array<ToolbarButton,41> &originalToolbar() {
    static const std::array<ToolbarButton,41> buttons = {{
#include "../third_party/notepadplusplus-toolbar/ToolbarData.inc"
    }};
    return buttons;
}
std::string_view bundledToolbarAsset(std::string_view name) {
    const auto it = toolbarAssets.find(name);
    return it == toolbarAssets.end() ? std::string_view{} : it->second;
}

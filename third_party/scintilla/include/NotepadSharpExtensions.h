#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
// Private host extensions; keep the public Scintilla interface unchanged.
constexpr unsigned NS_SCI_SETPRINTLINECONTEXT = 50000;
constexpr unsigned NS_SCI_GETPRINTLINECONTEXT = 50001;
constexpr unsigned NS_SCI_SETCHANGEHISTORYPROJECTION = 50002;
constexpr unsigned NS_SCI_GETEDITIONAT = 50003;
constexpr unsigned NS_SCI_GETEDITIONDELETESAT = 50004;
struct NSChangeHistorySpan {
    intptr_t begin,end;
    int edition;
    bool deletion;
};
struct NSChangeHistoryProjection {
    const NSChangeHistorySpan *spans;
    size_t count;
};
constexpr unsigned NS_SCI_CAPTURELAYOUT = 50005;
constexpr unsigned NS_SCI_GETLAYOUTSTAMP = 50006;
constexpr unsigned NS_SCI_SETLAYOUTPROJECTION = 50007;
constexpr unsigned NS_SCI_TYPECHARACTER = 50008;
constexpr unsigned NS_SCI_SETMARGINTEXTS = 50009;
constexpr unsigned NS_SCI_SETRIGHTCLICKKEEPSSELECTION = 50010;
constexpr unsigned NS_SCI_GETRIGHTCLICKKEEPSSELECTION = 50011;
constexpr unsigned NS_SCI_SETKEYBOARDOPTIONS = 50012;
constexpr unsigned NS_SCI_GETKEYBOARDOPTIONS = 50013;
constexpr uintptr_t NS_KEYBOARD_BLOCK_C0 = 1;
constexpr uintptr_t NS_KEYBOARD_COLUMN_TO_MULTI = 2;
constexpr unsigned NS_SCI_SETDRAGDROPENABLED = 50014;
constexpr unsigned NS_SCI_GETDRAGDROPENABLED = 50015;
struct NSLayoutStamp {
    uint64_t generation = 0;
    int width = 0, direction = 0;
    bool operator==(const NSLayoutStamp &b) const {
        return generation == b.generation && width == b.width && direction == b.direction;
    }
};
struct NSLineLayout {
    intptr_t line = 0;
    int characters = 0, beforeEol = 0;
    bool continuation = false;
    double indent = 0;
    double origin = 0;
    std::vector<int> starts;
    std::vector<double> positions;
};
// Captures fonts, styles, representations and tabs on the UI thread.
// A captured instance is measured by one worker and has no UI dependency.
class NSNativeLayout {
public:
    virtual ~NSNativeLayout() = default;
    virtual NSLineLayout measure(std::string_view text,std::string_view styles,uint64_t line) = 0;
    virtual bool unicodeLineEnds() const = 0;
};
using NSNativeLayoutPtr = std::shared_ptr<NSNativeLayout>;

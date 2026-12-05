#pragma once
#include <cstdint>

// The original multiple-run dialog measures physical lines, including macros
// that move upwards or remove lines without moving the caret.
class MacroLineRepeat {
public:
    MacroLineRepeat(uint64_t line,uint64_t lines)
        : current_(static_cast<int64_t>(line)),boundary_(static_cast<int64_t>(lines)-1) {}
    bool complete(uint64_t line,uint64_t lines) {
        ++runs_;
        if (runs_ > 2 && upwards_ != (lineDelta_ < 0) && countDelta_ >= 0) return true;
        upwards_ = lineDelta_ < 0;
        countDelta_ = static_cast<int64_t>(lines)-1-boundary_;
        lineDelta_ = static_cast<int64_t>(line)-current_;
        if (!lineDelta_ && countDelta_ >= 0) return true;
        if (countDelta_ < lineDelta_) boundary_ += countDelta_;
        current_ += lineDelta_;
        return current_ > boundary_ || current_ < 0 ||
            (!lineDelta_ && !current_ && (countDelta_ >= 0 || upwards_));
    }
private:
    int64_t current_,boundary_,lineDelta_ = 0,countDelta_ = 0;
    uint64_t runs_ = 0;
    bool upwards_ = false;
};

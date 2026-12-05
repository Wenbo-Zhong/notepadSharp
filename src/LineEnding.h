#pragma once
#include "Scintilla.h"
#include <cstdint>
#include <string>

// Original Buffer::getEOLFormatForm selects the first CRLF, CR or LF sequence.
class FirstLineEnding {
    int mode_ = -1;
    bool pendingCr_ = false;
public:
    explicit FirstLineEnding(int mode = -1) : mode_(mode) {}
    void scalar(uint32_t character) {
        if (mode_ >= 0) return;
        if (pendingCr_) { mode_ = character == '\n' ? SC_EOL_CRLF : SC_EOL_CR; pendingCr_ = false; }
        else if (character == '\r') pendingCr_ = true;
        else if (character == '\n') mode_ = SC_EOL_LF;
    }
    int mode(int fallback = -1) const { return pendingCr_ ? SC_EOL_CR : mode_ < 0 ? fallback : mode_; }
};
inline int firstLineEnding(const std::string &text,int fallback) {
    const auto first = text.find_first_of("\r\n");
    if (first == std::string::npos) return fallback;
    if (text[first] == '\n') return SC_EOL_LF;
    return first+1 < text.size() && text[first+1] == '\n' ? SC_EOL_CRLF : SC_EOL_CR;
}

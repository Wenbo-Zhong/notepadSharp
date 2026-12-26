#pragma once
#include "EditorBridge.h"
#include <algorithm>
#include <string>

// Read only a small slice of the in-memory view. Avoid SCI_GETLINE: a single
// physical line can be as large as the entire document.
inline wxString tabPreviewText(EditorBridge &view) {
    constexpr intptr_t maxBytes = 2048;
    constexpr size_t maxLines = 8, maxColumns = 64;
    const auto length = view.send(SCI_GETLENGTH);
    if (length <= 0) return {};
    const auto line = view.send(SCI_DOCLINEFROMVISIBLE,view.send(SCI_GETFIRSTVISIBLELINE));
    auto start = line > 0 ? view.send(SCI_POSITIONFROMLINE,line) : 0;
    if (start < 0 || start >= length) start = 0;
    const auto count = std::min(maxBytes,length-start);
    std::string bytes(size_t(count)+1,'\0');
    Sci_TextRangeFull range{{start,start+count},bytes.data()};
    if (view.send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)) != count) return {};
    bytes.resize(size_t(count));
    const bool truncated = start+count < length;
    if (truncated) {
        // Keep one byte of lookahead to avoid ending inside a UTF-8 scalar.
        size_t end = bytes.size()-1;
        while (end && (static_cast<unsigned char>(bytes[end])&0xc0) == 0x80) --end;
        bytes.resize(end);
    }
    std::string text;
    size_t row = 1, column = 0;
    for (size_t i = 0;i < bytes.size();++i) {
        const auto c = static_cast<unsigned char>(bytes[i]);
        if (c == '\r' || c == '\n') {
            if (c == '\r' && i+1 < bytes.size() && bytes[i+1] == '\n') ++i;
            if (row == maxLines) {
                if (i+1 < bytes.size() || truncated) text += "…";
                break;
            }
            ++row; column = 0; text += '\n';
        } else if (c == '\t') {
            for (size_t stop = column + 4-column%4;column < stop;++column) {
                if (column < maxColumns) text += ' ';
                else if (column == maxColumns) text += "…";
            }
        } else {
            if ((c&0xc0) != 0x80) ++column;
            if (column <= maxColumns) {
                if (c < 32 || c == 127) text += "·";
                else text += bytes[i];
            } else if (column == maxColumns+1 && (c&0xc0) != 0x80) text += "…";
        }
    }
    const auto last = text.find_last_not_of(" \n");
    if (last == std::string::npos) return {};
    text.resize(last+1);
    if (truncated && row < maxLines && column <= maxColumns) text += "…";
    return wxString::FromUTF8(text);
}

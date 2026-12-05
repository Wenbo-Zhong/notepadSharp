#pragma once
#include "Scintilla.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

enum class BinaryAction { Copy, Cut, Paste };

// Notepad++ uses GETSELTEXT for the payload length, GETTEXTRANGE for its
// contiguous selection, and REPLACESEL + ADDTEXT for length-aware insertion.
// The length excludes the terminating NUL (including in the pinned original).
template<class Send,class Read,class Write>
bool binaryEdit(BinaryAction action,Send send,Read read,Write write,uint64_t budget,std::string &error) {
    const auto get = [&](unsigned m,uintptr_t w = 0,intptr_t l = 0) { return send(m,w,l); };
    if (action != BinaryAction::Copy && get(SCI_GETREADONLY)) return true;
    std::string bytes;
    if (action == BinaryAction::Paste) {
        if (!read(bytes,budget,error)) return false;
        if (bytes.size() > budget) { error = "二进制内容超过选区文本资源限额，文档保留。"; return false; }
    } else {
        const auto length = get(SCI_GETSELTEXT);
        if (length <= 0) return true;
        if (uint64_t(length) > std::min<uint64_t>(budget,UINT32_MAX)) {
            error = "二进制选区超过资源限额或原版 32 位长度范围，文档和剪贴板保留。"; return false;
        }
        std::vector<char> buffer(static_cast<size_t>(length)+1,0);
        const auto begin = get(SCI_GETSELECTIONSTART);
        const auto end = std::min(get(SCI_GETSELECTIONEND),begin+length);
        Sci_TextRangeFull range{{begin,end},buffer.data()};
        get(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range));
        bytes.assign(buffer.data(),static_cast<size_t>(length));
        if (!write(bytes,error)) return false;
        if (action == BinaryAction::Copy) return true;
        bytes.clear();
    }
    get(SCI_BEGINUNDOACTION);
    get(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>(""));
    if (!bytes.empty()) get(SCI_ADDTEXT,bytes.size(),reinterpret_cast<intptr_t>(bytes.data()));
    get(SCI_ENDUNDOACTION);
    return true;
}

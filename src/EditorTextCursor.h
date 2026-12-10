#pragma once
#include "Scintilla.h"
#include "DelimiterTextCursor.h"
#include <algorithm>

// Reads only a bounded UTF-8 window from the live editor. No document copy.
class EditorTextCursor : public DelimiterTextCursor {
public:
    using Send = std::function<intptr_t(unsigned,uintptr_t,intptr_t)>;
    EditorTextCursor(Send send,uint64_t length,std::function<bool()> ready)
        : DelimiterTextCursor(length,[send = std::move(send),length](uint64_t p,uint64_t &begin,std::string &bytes) {
            begin = p > 32768 ? p-32768 : 0;
            const auto end = std::min(length,begin+65536);
            bytes.assign(static_cast<size_t>(end-begin)+1,0);
            Sci_TextRangeFull range{{static_cast<Sci_Position>(begin),static_cast<Sci_Position>(end)},bytes.data()};
            send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range));
            bytes.resize(static_cast<size_t>(end-begin));
        },std::move(ready)) {}
};

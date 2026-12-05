#pragma once
#include "Scintilla.h"
constexpr int changeHistoryMask = (1<<SC_MARKNUM_HISTORY_REVERTED_TO_ORIGIN) |
    (1<<SC_MARKNUM_HISTORY_SAVED) | (1<<SC_MARKNUM_HISTORY_MODIFIED) |
    (1<<SC_MARKNUM_HISTORY_REVERTED_TO_MODIFIED);
inline int changeHistoryFlags(int setting) {
    return setting ? SC_CHANGE_HISTORY_ENABLED | ((setting&1) ? SC_CHANGE_HISTORY_MARKERS : 0) |
        ((setting&2) ? SC_CHANGE_HISTORY_INDICATORS : 0) : SC_CHANGE_HISTORY_DISABLED;
}
template<class Send>
intptr_t nextChangedLine(const Send &send,bool backwards) {
    auto block = send(SCI_LINEFROMPOSITION,send(SCI_GETCURRENTPOS,0,0),0);
    const auto current = block,count = send(SCI_GETLINECOUNT,0,0);
    if (!backwards) {
        for (intptr_t i = current;i < count;++i) if (send(SCI_MARKERGET,i,0)&changeHistoryMask) {
            if (i != block) return i;
            ++block;
        }
        for (intptr_t i = 0;i <= current;++i) if (send(SCI_MARKERGET,i,0)&changeHistoryMask) return i;
    } else {
        while (block >= 0) {
            const auto line = send(SCI_MARKERPREVIOUS,block,changeHistoryMask);
            if (line < 0) break;
            if (line != block) return line;
            --block;
        }
        return send(SCI_MARKERPREVIOUS,count-1,changeHistoryMask);
    }
    return -1;
}
template<class Send>
void configureChangeHistory(const Send &send,int setting,bool nativeHistory = true) {
    send(SCI_SETMARGINTYPEN,2,SC_MARGIN_COLOUR);
    send(SCI_SETMARGINMASKN,2,changeHistoryMask);
    send(SCI_SETMARGINWIDTHN,2,(setting&1) ? 9 : 0);
    if (nativeHistory) send(SCI_SETCHANGEHISTORY,changeHistoryFlags(setting),0);
}

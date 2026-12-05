#pragma once
#include "Scintilla.h"
#include <algorithm>
#include <cstdint>
#include <functional>
#include <istream>
#include <ostream>

// Original offsets are main minus secondary, in display lines and whole
// character columns. Pixels are converted with each view's own "P" width.
struct ViewSync {
    bool vertical = false, horizontal = false, zoom = false;
    intptr_t lineDelta = 0, columnDelta = 0;
};
using ViewSyncSend = std::function<intptr_t(unsigned,uintptr_t,intptr_t)>;
inline intptr_t viewColumnWidth(const ViewSyncSend &send) {
    return std::max<intptr_t>(1,send(SCI_TEXTWIDTH,STYLE_DEFAULT,reinterpret_cast<intptr_t>("P")));
}
inline intptr_t viewColumn(const ViewSyncSend &send) {
    return send(SCI_GETXOFFSET,0,0)/viewColumnWidth(send);
}
inline intptr_t syncedLine(const ViewSync &state,bool fromSecondary,intptr_t line) {
    return std::max<intptr_t>(0,line+(fromSecondary ? state.lineDelta : -state.lineDelta));
}
inline intptr_t syncedX(const ViewSync &state,bool fromSecondary,const ViewSyncSend &from,const ViewSyncSend &to) {
    const auto column = std::max<intptr_t>(0,viewColumn(from)+(fromSecondary ? state.columnDelta : -state.columnDelta));
    return std::min<intptr_t>(INT32_MAX,column*viewColumnWidth(to));
}
inline void writeViewSync(std::ostream &out,const ViewSync &state) {
    out << state.vertical << ' ' << state.horizontal << ' ' << state.zoom << ' '
        << state.lineDelta << ' ' << state.columnDelta;
}
inline bool readViewSync(std::istream &in,ViewSync &state) {
    return bool(in >> state.vertical >> state.horizontal >> state.zoom >> state.lineDelta >> state.columnDelta) &&
        state.lineDelta >= -INT64_MAX && state.lineDelta <= INT64_MAX &&
        state.columnDelta >= -INT32_MAX && state.columnDelta <= INT32_MAX;
}

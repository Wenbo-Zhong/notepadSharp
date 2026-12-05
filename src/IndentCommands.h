#pragma once
#include "Scintilla.h"
#include <algorithm>

// NppCommands::IDM_EDIT_INS_TAB / IDM_EDIT_RMV_TAB and
// ScintillaEditView::setLineIndent. A single-line menu action is distinct from
// pressing Tab, and uses the tab width even when the indent width differs.
template<class Send>
void executeMenuIndent(bool forwards,Send send) {
    if (send(SCI_GETREADONLY,0,0)) return;
    auto begin = send(SCI_GETSELECTIONSTART,0,0),end = send(SCI_GETSELECTIONEND,0,0);
    const auto line = send(SCI_LINEFROMPOSITION,begin,0);
    if (send(SCI_GETSELECTIONS,0,0) > 1 || line != send(SCI_LINEFROMPOSITION,end,0)) {
        send(forwards ? SCI_TAB : SCI_BACKTAB,0,0); return;
    }
    const auto columns = send(SCI_GETLINEINDENTATION,line,0);
    const auto width = send(SCI_GETTABWIDTH,0,0);
    const auto before = send(SCI_GETLINEINDENTPOSITION,line,0);
    send(SCI_BEGINUNDOACTION,0,0);
    send(SCI_SETLINEINDENTATION,line,std::max<intptr_t>(0,columns+(forwards ? width : -width)));
    const auto after = send(SCI_GETLINEINDENTPOSITION,line,0);
    const auto move = [&](intptr_t position) {
        if (after > before && position >= before) return position+after-before;
        if (after < before && position >= after)
            return position >= before ? position+after-before : after;
        return position;
    };
    // The original obtains the ordered selection range and sets it back.
    send(SCI_SETSEL,move(begin),move(end));
    send(SCI_ENDUNDOACTION,0,0);
}

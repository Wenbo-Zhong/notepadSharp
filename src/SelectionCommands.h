#pragma once
#include "App.h"
#include "Scintilla.h"

inline bool occurrenceCommandId(int c) {
    return c == CmdSelectNextOccurrence || c == CmdSelectAllOccurrences ||
        (c >= CmdSelectNextCase && c <= CmdSelectSkip);
}
inline bool occurrenceEach(int c) {
    return c == CmdSelectAllOccurrences || (c >= CmdSelectAllCase && c <= CmdSelectAllCaseWord);
}
inline int occurrenceFlags(int c,int last = 0) {
    if (c == CmdSelectSkip || c == CmdSelectUndo) return last;
    if (c == CmdSelectNextCase || c == CmdSelectAllCase) return SCFIND_MATCHCASE;
    if (c == CmdSelectNextWord || c == CmdSelectAllWord) return SCFIND_WHOLEWORD;
    if (c == CmdSelectNextCaseWord || c == CmdSelectAllCaseWord) return SCFIND_MATCHCASE|SCFIND_WHOLEWORD;
    return 0;
}
inline bool beginEndCommandId(int c) { return c == CmdBeginEndSelection || c == CmdBeginEndRectangle; }
template<class Send>
void executeOccurrenceCommand(int command,int &flags,Send send) {
    if (command == CmdSelectUndo) {
        const auto count = send(SCI_GETSELECTIONS,0,0);
        if (count > 0) send(SCI_DROPSELECTIONN,count-1,0);
        return;
    }
    flags = occurrenceFlags(command,flags);
    if (occurrenceEach(command) && send(SCI_GETSELECTIONSTART,0,0) == send(SCI_GETSELECTIONEND,0,0)) {
        const auto caret = send(SCI_GETCURRENTPOS,0,0);
        const auto start = send(SCI_WORDSTARTPOSITION,caret,true),end = send(SCI_WORDENDPOSITION,caret,true);
        if (start != end) {
            send(SCI_SETSELECTIONSTART,start,0); send(SCI_SETSELECTIONEND,end,0);
        }
    }
    send(SCI_TARGETWHOLEDOCUMENT,0,0); send(SCI_SETSEARCHFLAGS,flags,0);
    send(occurrenceEach(command) ? SCI_MULTIPLESELECTADDEACH : SCI_MULTIPLESELECTADDNEXT,0,0);
    if (command == CmdSelectSkip) {
        const auto count = send(SCI_GETSELECTIONS,0,0);
        if (count > 1) send(SCI_DROPSELECTIONN,count-2,0);
    }
}

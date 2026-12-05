#pragma once
#include "App.h"
#include "Scintilla.h"
#include <algorithm>

inline FindRequest searchRequestFromHistory(const SearchHistory &history) {
    FindRequest request;
    if (!history.find.empty()) request.find = history.find.front();
    if (!history.replace.empty()) request.replace = history.replace.front();
    request.regex = history.syntax == 2; request.extended = history.syntax == 1;
    request.matchCase = history.matchCase; request.wholeWord = !request.regex && history.matchWord;
    request.wrapAround = history.wrap;
    request.backwards = !history.directionDown && (!request.regex || history.regexBackward);
    request.dotMatchesNewline = history.dotAll; request.markLine = history.markLine; request.purge = history.purge;
    return request;
}

inline void setFindSelectionScope(FindRequest &seed,const EditorSettings &settings,
    uint64_t characters,bool allowed) {
    seed.selectionAvailable = allowed;
    if (settings.inSelectionThreshold != 0)
        seed.inSelection = allowed && characters >= uint64_t(settings.inSelectionThreshold);
}

inline FindRequest nativeFindDialogSeed(FindRequest seed,const EditorSettings &settings,
    const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &send) {
    auto first = send(SCI_GETSELECTIONSTART,0,0),last = send(SCI_GETSELECTIONEND,0,0);
    seed.selectionSeed = true; seed.autoFilled = false;
    if (settings.fillFindSelection && settings.fillFindCaret && first == last) {
        first = send(SCI_WORDSTARTPOSITION,first,true); last = send(SCI_WORDENDPOSITION,last,true);
        if (last > first) {
            send(SCI_SETSELECTIONSTART,first,0); send(SCI_SETSELECTIONEND,last,0);
        }
    }
    const auto count = send(SCI_COUNTCHARACTERS,first,last);
    const bool allowed = count > 0 && send(SCI_GETSELECTIONS,0,0) == 1 &&
        send(SCI_GETSELECTIONMODE,0,0) != SC_SEL_RECTANGLE && send(SCI_GETSELECTIONMODE,0,0) != SC_SEL_THIN;
    setFindSelectionScope(seed,settings,uint64_t(std::max<intptr_t>(0,count)),allowed);
    if (settings.fillFindSelection && count > 0 && count <= settings.fillFindThreshold) {
        const auto length = send(SCI_GETSELTEXT,0,0);
        if (length > 0 && uint64_t(length) <= ResourceLimits::mib(settings.resources.selectionTextMiB)) {
            std::string selected(size_t(length)+1,'\0');
            const auto copied = send(SCI_GETSELTEXT,0,reinterpret_cast<intptr_t>(selected.data()));
            if (copied >= 0 && copied <= length) {
                selected.resize(size_t(copied));
                if (!selected.empty() && selected.back() == '\0') selected.pop_back();
                if (selected.find('\0') == std::string::npos) { seed.find = std::move(selected); seed.autoFilled = true; }
            }
        }
    }
    return seed;
}

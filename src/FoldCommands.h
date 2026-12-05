#pragma once
#include "Scintilla.h"
#include "SciLexer.h"
#include <vector>

inline bool indentationBasedFolds(const std::string &lexer) {
    return lexer == "python" || lexer == "coffeescript" || lexer == "haskell" ||
        lexer == "nimrod" || lexer == "nim" || lexer == "vb" || lexer == "yaml";
}

template<class Send>
void executeFoldLevel(const Send &send,int target,bool expand) {
    const auto lexer = send(SCI_GETLEXER,0,0);
    const bool indentation = lexer == SCLEX_PYTHON || lexer == SCLEX_COFFEESCRIPT ||
        lexer == SCLEX_HASKELL || lexer == SCLEX_NIMROD || lexer == SCLEX_VB || lexer == SCLEX_YAML;
    send(SCI_COLOURISE,0,-1);
    std::vector<int> levels;
    for (intptr_t n = 0,count = send(SCI_GETLINECOUNT,0,0);n < count;++n) {
        const auto fold = send(SCI_GETFOLDLEVEL,n,0);
        if (!(fold&SC_FOLDLEVELHEADERFLAG)) continue;
        const auto level = static_cast<int>(fold&SC_FOLDLEVELNUMBERMASK);
        while (!levels.empty() && level <= levels.back()) levels.pop_back();
        levels.push_back(level);
        if ((indentation ? int(levels.size())-1 : level-SC_FOLDLEVELBASE) == target)
            send(SCI_FOLDLINE,n,expand ? SC_FOLDACTION_EXPAND : SC_FOLDACTION_CONTRACT);
    }
}

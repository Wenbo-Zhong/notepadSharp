#pragma once
#include <array>
#include <cstdint>
#include <string>
#include "LineBookmarks.h"
#include "DiskSelections.h"
#include "DiskSyntax.h"
#include "TabPlacement.h"
#include "ViewSync.h"

struct PagedFoldState {
    uint64_t line = 0, begin = 0, end = 0;
};

struct PagedViewState {
    uint64_t begin = 0, anchor = 0, caret = 0;
    int firstLine = 0, xOffset = 0;
    bool hex = false;
    bool details = false;
    DiskSelections selections;
    std::vector<PagedFoldState> folds;
    std::vector<DiskDocument::Match> hidden; // UTF-8 intervals, independent of syntax folds.
    int virtualSpace = 0,multiPaste = SC_MULTIPASTE_ONCE,wrap = SC_WRAP_CHAR,zoom = 0;
    bool multipleTyping = true;
    int direction = SC_BIDIRECTIONAL_DISABLED;
};

struct PagedSession {
    std::string path, recovery, encoding;
    std::string bufferName;
    bool tabRenamed = false;
    std::array<PagedViewState,2> views;
    bool dual = false, horizontal = false, secondary = false;
    int tabIndex = -1;
    bool selected = false, map = false, syncScroll = false, following = false;
    ViewSync synchronization;
    bool pinned = false, readOnly = false, autoComplete = true;
    int tabColor = -1;
    LineBookmarks bookmarks;
    bool hasSyntax = false, modified = false, originalCharset = false;
    SyntaxConfiguration syntax;
    // Only manual capture owns immutable extents; checkpoints keep lightweight references.
    std::shared_ptr<DiskDocument> archiveSource;
    std::shared_ptr<DiskSyntax> preparedSyntax;
    TabPlacement tabs;
};

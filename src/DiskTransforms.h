#pragma once
#include "App.h"
#include "TextAlgorithms.h"
#include "LineTransforms.h"
#include <optional>

struct DiskTransformRequest {
    ResourceLimits resources;
    Command command = CmdTrimTrailing;
    uint64_t begin = 0, end = 0;
    uint64_t caret = UINT64_MAX;
    int tabWidth = 4;
    std::string eol = "\n", lexer, language;
    std::shared_ptr<const CustomLanguage> custom;
    std::optional<CommentSyntax> comments;
    bool column = false;
    ColumnRequest insertion;
    LineSortOptions sortOptions;
    // Working sets are bounded independently of document size; these limits are also test seams.
    size_t maxLineBytes = 16*1024*1024, runBytes = 8*1024*1024;
};
bool diskTransformCommand(Command command);

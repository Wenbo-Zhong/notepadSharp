#pragma once
#include "StreamArtifacts.h"

struct DiskNativeSearchResult {
    bool found = false;
    DiskDocument::Match match;
};
// SCI_SEARCHNEXT/PREV retain SearchAnchor and select backwards on both directions.
// These messages use Scintilla's native regex engines, separately from Find dialog queries.
bool searchDiskNative(const DiskDocument &document,const StreamArtifacts::PrintSnapshot &snapshot,
    const std::string &pattern,unsigned flags,uint64_t anchor,bool backwards,
    DiskNativeSearchResult &result,DiskDocument::Progress &progress,std::string &error);

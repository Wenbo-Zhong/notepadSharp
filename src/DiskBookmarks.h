#pragma once
#include "App.h"
#include "DiskDocument.h"
#include "LineBookmarks.h"

bool diskBookmarkCommand(Command command);
bool remapDiskBookmarks(const DiskDocument &before,const DiskDocument &after,LineBookmarks &bookmarks,
    DiskDocument::Progress &progress,std::string &error);
// Copy returns UTF-8 and never modifies the document; cut must copy successfully before deleting.
bool editDiskBookmarks(DiskDocument &document,Command command,LineBookmarks &bookmarks,
    const std::string &paste,std::string &copied,DiskDocument::Progress &progress,std::string &error,
    const ResourceLimits &limits = {});

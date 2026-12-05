#pragma once
#include "DiskDocument.h"
#include "Settings.h"
#include <algorithm>

inline bool applyDiskOpeningEncoding(DiskDocument &document,const EditorSettings &settings,
    DiskDocument::Progress &progress,std::string &error) {
    if (settings.detectEncoding) return true;
    std::string prefix;
    if (!document.read(0,std::min<uint64_t>(4,document.size()),prefix,error)) return false;
    const bool bom = prefix.compare(0,3,"\xef\xbb\xbf") == 0 || prefix.compare(0,2,"\xff\xfe") == 0 ||
        prefix.compare(0,2,"\xfe\xff") == 0 || prefix.compare(0,4,std::string("\0\0\xfe\xff",4)) == 0;
    if (bom) return true;
    if (settings.openAnsiAsUtf8 && document.reinterpretEncoding("UTF-8",progress,error)) return true;
    if (progress.cancel) return false;
    error.clear();
    return document.reinterpretEncoding(settings.ansiEncoding,progress,error);
}

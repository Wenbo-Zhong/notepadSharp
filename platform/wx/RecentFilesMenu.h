#pragma once
#include "Settings.h"
#include <wx/string.h>
#ifdef _WIN32
#include <shlwapi.h>
#endif

inline wxString compactRecentPath(const wxString &path,int length) {
    if (length < 0) return path.length() < 260 ? path : path.Left(127)+"..."+path.Right(130);
    const auto slash = path.find_last_of("/\\");
    if (!length) return slash == wxString::npos ? path : path.Mid(slash+1);
#ifdef _WIN32
    std::vector<wchar_t> buffer(size_t(length)+1);
    if (PathCompactPathExW(buffer.data(),path.wc_str(),length+1,0)) return wxString(buffer.data());
    return {};
#else
    if (path.length() <= size_t(length)) return path;
    if (length <= 3) return wxString('.',length);
    if (slash == wxString::npos) return path.Left(length-3)+"...";
    const auto tail = path.Mid(slash);
    if (tail.length()+3 <= size_t(length)) return path.Left(length-tail.length()-3)+"..."+tail;
    if (length <= 7) return "..."+path.Mid(slash,1)+wxString('.',length-4);
    return "..."+path.Mid(slash,1)+path.Mid(slash+1,length-7)+"...";
#endif
}

inline wxString recentFileMenuLabel(const std::string &path,size_t index,const EditorSettings &settings) {
    auto label = compactRecentPath(wxString::FromUTF8(path),settings.recentFileLength);
    label.Replace("&","&&");
    const auto number = wxString::Format("%zu",index+1);
    const auto prefix = index < 9 ? "&"+number : number.Left(number.length()-1)+"&"+number.Right(1);
    return prefix+": "+label;
}

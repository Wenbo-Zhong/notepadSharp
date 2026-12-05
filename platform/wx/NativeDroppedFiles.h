#pragma once
#include <wx/filename.h>
#include <wx/filesys.h>
#include <wx/tokenzr.h>
#include <wx/uri.h>

inline wxArrayString nativeDroppedFiles(const wxString &input) {
    wxArrayString files;
    // Cocoa and Windows notify one literal path at a time. Preserve spaces,
    // Unicode, percent signs and even newlines in a real filename.
    if (wxFileName(input).IsAbsolute()) { files.Add(input); return files; }
    wxStringTokenizer tokens(input,"\r\n",wxTOKEN_STRTOK);
    while (tokens.HasMoreTokens()) {
        const auto token = tokens.GetNextToken();
        if (token.StartsWith("#")) continue;
        wxURI uri(token);
        if (uri.GetScheme().CmpNoCase("file") != 0) continue;
        const auto path = wxFileSystem::URLToFileName(token).GetFullPath();
        if (!path.empty()) files.Add(path);
    }
    return files;
}

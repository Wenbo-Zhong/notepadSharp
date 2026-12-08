#pragma once
#include <wx/string.h>
#include <string>

namespace notepadsharp::wxui {
inline wxString W(const std::string &text) { return wxString::FromUTF8(text); }
inline std::string U(const wxString &text) {
    const auto bytes = text.ToUTF8();
    return bytes.data() ? std::string(bytes.data(),bytes.length()) : std::string();
}
} // namespace notepadsharp::wxui

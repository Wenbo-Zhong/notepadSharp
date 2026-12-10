#pragma once
#include <string>
#include <cstdint>
#include <unicode/uchar.h>
#include <unicode/utf8.h>

inline std::string trimDocumentName(const std::string &name) {
    const auto first = name.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return name.substr(first,name.find_last_not_of(" \t\r\n")-first+1);
}

inline size_t documentNameUnits(const std::string &name) {
    size_t units = 0;
    for (int32_t n = 0;n < static_cast<int32_t>(name.size());) {
        UChar32 cp;
        U8_NEXT(name.data(),n,static_cast<int32_t>(name.size()),cp);
        if (cp < 0) return SIZE_MAX;
        units += cp > 0xffff ? 2 : 1;
    }
    return units;
}
inline bool validDocumentName(const std::string &name,size_t maximum = 63) {
    return !name.empty() && name.size() <= maximum*4 &&
        name.find_first_of("<>:\"/\\|?*\t\r\n\0",0,14) == std::string::npos && documentNameUnits(name) <= maximum;
}

// Windows' original tab lookup compares the complete buffer identity without
// case sensitivity. Keep this independent of the host filesystem's rules.
inline std::u32string documentNameKey(const std::string &name) {
    std::u32string key;
    for (int32_t n = 0;n < static_cast<int32_t>(name.size());) {
        UChar32 cp;
        const auto previous = n;
        U8_NEXT(name.data(),n,static_cast<int32_t>(name.size()),cp);
        key += static_cast<char32_t>(cp < 0 ? static_cast<unsigned char>(name[previous]) : u_tolower(cp));
    }
    return key;
}

inline size_t untitledDocumentNumber(const std::string &name,const std::string &prefix) {
    const auto prefixUnits = documentNameUnits(prefix);
    size_t units = 0;
    int32_t position = 0;
    while (units < prefixUnits && position < static_cast<int32_t>(name.size())) {
        UChar32 cp;
        U8_NEXT(name.data(),position,static_cast<int32_t>(name.size()),cp);
        if (cp < 0) return 0;
        units += cp > 0xffff ? 2 : 1;
    }
    if (units != prefixUnits) return 0;
    auto n = static_cast<size_t>(position);
    while (n < name.size() && (name[n] == ' ' || name[n] == '\t')) ++n;
    if (n < name.size() && name[n] == '+') ++n;
    size_t number = 0;
    for (;n < name.size() && name[n] >= '0' && name[n] <= '9';++n) {
        if (number > (SIZE_MAX-9)/10) return 0;
        number = number*10+name[n]-'0';
    }
    return number;
}

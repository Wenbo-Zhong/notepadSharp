#pragma once
#include <unicode/uchar.h>
#include <cstdint>
inline int searchWordClass(uint32_t cp) {
    if (cp < 128) {
        if (cp == '_' || u_isalnum(cp)) return 1;
        if (cp == ' ' || (cp >= 9 && cp <= 13)) return 0;
        return 2;
    }
    switch (u_charType(cp)) {
    case U_SPACE_SEPARATOR: case U_LINE_SEPARATOR: case U_PARAGRAPH_SEPARATOR:
    case U_CONTROL_CHAR: case U_FORMAT_CHAR: case U_SURROGATE: case U_PRIVATE_USE_CHAR:
    case U_UNASSIGNED: return 0;
    case U_DASH_PUNCTUATION: case U_START_PUNCTUATION: case U_END_PUNCTUATION:
    case U_CONNECTOR_PUNCTUATION: case U_OTHER_PUNCTUATION: case U_INITIAL_PUNCTUATION:
    case U_FINAL_PUNCTUATION: case U_MATH_SYMBOL: case U_CURRENCY_SYMBOL:
    case U_MODIFIER_SYMBOL: case U_OTHER_SYMBOL: return 2;
    default: return 1;
    }
}
inline bool searchIcuWord(int32_t cp) {
    if (cp < 0) return false;
    const auto type = u_charType(cp);
    return u_hasBinaryProperty(cp,UCHAR_ALPHABETIC) || u_hasBinaryProperty(cp,UCHAR_JOIN_CONTROL) ||
        type == U_NON_SPACING_MARK || type == U_COMBINING_SPACING_MARK || type == U_ENCLOSING_MARK ||
        type == U_DECIMAL_DIGIT_NUMBER || type == U_CONNECTOR_PUNCTUATION;
}

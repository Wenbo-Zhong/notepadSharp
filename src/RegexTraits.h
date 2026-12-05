#pragma once
#include "IcuData.h"
#include <boost/regex.hpp>
#include <unicode/uchar.h>

// Preserve Boost syntax, but do not depend on the process locale being UTF-8.
class UnicodeRegexTraits : public boost::cpp_regex_traits<wchar_t> {
public:
    UnicodeRegexTraits() { initializeIcuData(); }
    wchar_t translate_nocase(wchar_t c) const { return static_cast<wchar_t>(u_tolower(c)); }
    wchar_t translate(wchar_t c) const { return c; }
    wchar_t translate(wchar_t c,bool icase) const { return icase?translate_nocase(c):c; }
    wchar_t tolower(wchar_t c) const { return translate_nocase(c); }
    wchar_t toupper(wchar_t c) const { return static_cast<wchar_t>(u_toupper(c)); }
    char_class_type lookup_classname(const wchar_t *first,const wchar_t *last) const {
        std::wstring name(first,last);
        for(auto &c:name) c=tolower(c);
        const char_class_type masks[]={0,Alpha|Digit,Alpha,Blank,Control,Digit,Digit,Graph,
            Horizontal,Lower,Lower,Print,Punctuation,Space,Space,Upper,Unicode,Upper,Vertical,
            Alpha|Digit|Word,Alpha|Digit|Word,Hex};
        return masks[1+boost::BOOST_REGEX_DETAIL_NS::get_default_class_id(name.data(),name.data()+name.size())];
    }
    bool isctype(wchar_t c,char_class_type mask) const {
        const bool vertical = c=='\n'||c=='\r'||c=='\v'||c=='\f'||c==0x85||c==0x2028||c==0x2029;
        return ((mask&Alpha)&&u_isalpha(c)) || ((mask&Digit)&&u_isdigit(c)) ||
            ((mask&Control)&&u_iscntrl(c)) || ((mask&Graph)&&u_isgraph(c)) ||
            ((mask&Lower)&&u_islower(c)) || ((mask&Upper)&&u_isupper(c)) ||
            ((mask&Print)&&u_isprint(c)) || ((mask&Punctuation)&&u_ispunct(c)) ||
            ((mask&Space)&&u_isUWhiteSpace(c)) || ((mask&Hex)&&u_isxdigit(c)) ||
            ((mask&Unicode)&&c>=0x100) || ((mask&Word)&&c=='_') ||
            ((mask&Vertical)&&vertical) ||
            ((mask&(Horizontal|Blank))&&u_isUWhiteSpace(c)&&!vertical);
    }
private:
    enum : char_class_type { Alpha=1,Digit=2,Blank=4,Control=8,Graph=16,Lower=32,Print=64,
        Punctuation=128,Space=256,Upper=512,Unicode=1024,Vertical=2048,Word=4096,Hex=8192,Horizontal=16384 };
};

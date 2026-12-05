#pragma once
#include "TextEncoding.h"
#include <array>
#include <cstdio>
#include <map>
#include <string>

namespace CharacterTable {
// PowerEditor WinControls/AnsiCharPanel/asciiListView.cpp at the pinned reference.
inline const std::map<int,std::string> names = {
    {33,"excl"},{34,"quot"},{35,"num"},{36,"dollar"},{37,"percnt"},{38,"amp"},{39,"apos"},
    {40,"lpar"},{41,"rpar"},{42,"ast"},{43,"plus"},{44,"comma"},{45,"minus"},{46,"period"},
    {47,"sol"},{58,"colon"},{59,"semi"},{60,"lt"},{61,"equals"},{62,"gt"},{63,"quest"},
    {64,"commat"},{91,"lbrack"},{92,"bsol"},{93,"rbrack"},{94,"Hat"},{95,"lowbar"},
    {96,"grave"},{123,"lbrace"},{124,"vert"},{125,"rbrace"},
    {128,"euro"},{130,"sbquo"},{131,"fnof"},{132,"bdquo"},{133,"hellip"},{134,"dagger"},
    {135,"Dagger"},{136,"circ"},{137,"permil"},{138,"Scaron"},{139,"lsaquo"},{140,"OElig"},
    {142,"Zcaron"},{145,"lsquo"},{146,"rsquo"},{147,"ldquo"},{148,"rdquo"},{149,"bull"},
    {150,"ndash"},{151,"mdash"},{152,"tilde"},{153,"trade"},{154,"scaron"},{155,"rsaquo"},
    {156,"oelig"},{158,"zcaron"},{159,"Yuml"}
};
inline const char *latinNames[] = {
    "nbsp","iexcl","cent","pound","curren","yen","brvbar","sect","uml","copy","ordf","laquo",
    "not","shy","reg","macr","deg","plusmn","sup2","sup3","acute","micro","para","middot",
    "cedil","sup1","ordm","raquo","frac14","frac12","frac34","iquest",
    "Agrave","Aacute","Acirc","Atilde","Auml","Aring","AElig","Ccedil","Egrave","Eacute","Ecirc","Euml",
    "Igrave","Iacute","Icirc","Iuml","ETH","Ntilde","Ograve","Oacute","Ocirc","Otilde","Ouml","times",
    "Oslash","Ugrave","Uacute","Ucirc","Uuml","Yacute","THORN","szlig",
    "agrave","aacute","acirc","atilde","auml","aring","aelig","ccedil","egrave","eacute","ecirc","euml",
    "igrave","iacute","icirc","iuml","eth","ntilde","ograve","oacute","ocirc","otilde","ouml","divide",
    "oslash","ugrave","uacute","ucirc","uuml","yacute","thorn","yuml"
};
inline const int extendedNumbers[] = {
    8364,-1,8218,402,8222,8230,8224,8225,710,8240,352,8249,338,-1,381,-1,
    -1,8216,8217,8220,8221,8226,8211,8212,732,8482,353,8250,339,-1,382,376
};
inline std::string codec(std::string encoding) {
    const auto name = TextEncoding::codecName(encoding);
    return name.empty() || name.compare(0,3,"UTF") == 0 || name.compare(0,3,"utf") == 0 ?
        "Windows-1252" : encoding;
}
inline std::string character(unsigned char value,const std::string &encoding) {
    if (!value) return std::string(1,'\0');
    std::string text,error;
    if (!TextEncoding::decodeAs(std::string(1,static_cast<char>(value)),codec(encoding),text,error))
        return "\xEF\xBF\xBD";
    return text;
}
inline std::array<std::string,6> row(unsigned char value,const std::string &encoding) {
    static const char *controls[] = {"NULL","SOH","STX","ETX","EOT","ENQ","ACK","BEL","BS","TAB",
        "LF","VT","FF","CR","SO","SI","DLE","DC1","DC2","DC3","DC4","NAK","SYN","ETB","CAN",
        "EM","SUB","ESC","FS","GS","RS","US"};
    char hex[12]; std::snprintf(hex,sizeof(hex),"%02X",value);
    std::array<std::string,6> result{std::to_string(value),hex,
        value < 32 ? controls[value] : value == 32 ? "Space" : value == 127 ? "DEL" : character(value,encoding)};
    if (TextEncoding::codecName(codec(encoding)) != TextEncoding::codecName("Windows-1252")) return result;
    const auto named = names.find(value);
    if (value >= 160) result[3] = "&"+std::string(latinNames[value-160])+";";
    else if (named != names.end()) result[3] = "&"+named->second+";";
    const int number = value == 45 ? 8722 : value >= 128 && value < 160 ? extendedNumbers[value-128] :
        (value >= 32 && value <= 126) || value >= 160 ? value : -1;
    if (number >= 0) {
        result[4] = "&#"+std::to_string(number)+";";
        std::snprintf(hex,sizeof(hex),"%x",number); result[5] = "&#x"+std::string(hex)+";";
    }
    return result;
}
}

#pragma once
#include <cstdint>
#include <string>
#include <vector>
std::string unicodeFold(const std::string &text);
enum class LineOrder { Folded, Integer, Decimal, Natural, Lexical, Length, DecimalComma, Locale, Random };
struct LineSortOptions {
    std::string locale;
    bool caseSensitive = false, digitsAsNumbers = false, ignoreDiacritics = false, ignoreSymbols = false;
    // Rectangular keys use Unicode character offsets, with equal offsets meaning to end of line.
    size_t fromColumn = 0, toColumn = 0;
    int tabWidth = 4;
    uint64_t randomSeed = 0;
};
struct TextLineKey {
    std::string text, digits;
    bool valid = false;
    int sign = 0;
    int64_t power = 0;
    uint64_t length = 0;
    double numeric = 0;
    bool empty = false;
};
TextLineKey textLineKey(const std::string &line,LineOrder order,const LineSortOptions &options = {},uint64_t index = 0);
int compareTextLineKeys(const TextLineKey &a,const TextLineKey &b,LineOrder order,bool descending);
void sortTextLines(std::vector<std::string> &lines, LineOrder order, bool descending,const LineSortOptions &options = {},
    std::vector<size_t> *permutation = nullptr);
uint64_t lineRandomSeed();
std::string editorDateTime(bool longDate,bool custom,bool reverse,const std::string &pattern,double milliseconds = -1);

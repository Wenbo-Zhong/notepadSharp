#include "TextAlgorithms.h"
#include "IcuData.h"
#include <unicode/unistr.h>
#include <unicode/coll.h>
#include <unicode/calendar.h>
#include <unicode/locid.h>
#include <unicode/datefmt.h>
#include <unicode/smpdtfmt.h>
#include <algorithm>
#include <cstdint>
#include <numeric>
#include <random>
#include <sstream>
#include <stdexcept>
#include <memory>
std::string unicodeFold(const std::string &text) {
    initializeIcuData();
    auto value = icu::UnicodeString::fromUTF8(icu::StringPiece(text.data(),static_cast<int32_t>(text.size())));
    value.foldCase();
    std::string folded; value.toUTF8String(folded); return folded;
}
namespace {
bool digit(char c) { return c >= '0' && c <= '9'; }
int compareNatural(const std::string &a, const std::string &b,bool integers = false) {
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        const bool negativeA = integers && a[i] == '-' && i+1 < a.size() && digit(a[i+1]);
        const bool negativeB = integers && b[j] == '-' && j+1 < b.size() && digit(b[j+1]);
        if ((digit(a[i]) || negativeA) && (digit(b[j]) || negativeB)) {
            if (negativeA != negativeB) return negativeA ? -1 : 1;
            if (negativeA) { ++i; ++j; }
            const auto beginA = i, beginB = j;
            while (i < a.size() && digit(a[i])) ++i;
            while (j < b.size() && digit(b[j])) ++j;
            auto firstA = beginA, firstB = beginB;
            while (firstA < i && a[firstA] == '0') ++firstA;
            while (firstB < j && b[firstB] == '0') ++firstB;
            const int sign = negativeA ? -1 : 1;
            if (i-firstA != j-firstB) return (i-firstA < j-firstB ? -1 : 1)*sign;
            const auto cmp = a.compare(firstA,i-firstA,b,firstB,j-firstB);
            if (cmp) return (cmp < 0 ? -1 : 1)*sign;
            if (integers && firstA-beginA != firstB-beginB)
                return firstA-beginA > firstB-beginB ? -1 : 1;
        } else {
            if (a[i] != b[j]) return static_cast<unsigned char>(a[i]) < static_cast<unsigned char>(b[j]) ? -1 : 1;
            ++i; ++j;
        }
    }
    return i == a.size() ? (j == b.size() ? 0 : -1) : 1;
}
uint64_t mixed(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL; x = (x^(x>>30))*0xbf58476d1ce4e5b9ULL;
    x = (x^(x>>27))*0x94d049bb133111ebULL; return x^(x>>31);
}
}
uint64_t lineRandomSeed() { std::random_device random; return (uint64_t(random())<<32)^random(); }
TextLineKey textLineKey(const std::string &line,LineOrder order,const LineSortOptions &options,uint64_t index) {
    initializeIcuData();
    std::string input = line;
    if (options.toColumn) {
        const auto atColumn = [&](size_t wanted) {
            size_t p = 0,column = 0;
            while (p < line.size() && column < wanted) {
                column += order == LineOrder::Locale && line[p] == '\t' ?
                    std::max(1,options.tabWidth)-column%std::max(1,options.tabWidth) : 1;
                ++p; while (p < line.size() && (static_cast<unsigned char>(line[p])&0xc0) == 0x80) ++p;
            }
            return p;
        };
        const auto begin = atColumn(options.fromColumn);
        const auto end = options.toColumn == options.fromColumn ? line.size() : atColumn(options.toColumn);
        input = line.substr(begin,end-begin);
    }
    TextLineKey key;
    if (order == LineOrder::Decimal || order == LineOrder::DecimalComma) {
        const auto end = input.find_first_not_of(order == LineOrder::DecimalComma ? " \t\r\n0123456789,-" : " \t\r\n0123456789.-");
        input.resize(end == std::string::npos ? input.size() : end);
        key.empty = input.find_first_not_of(" \t\r\n") == std::string::npos;
        if (key.empty) { key.valid = true; return key; }
        if (order == LineOrder::DecimalComma) std::replace(input.begin(),input.end(),',','.');
        std::istringstream number(input); number.imbue(std::locale::classic());
        number >> key.numeric; key.valid = !number.fail();
        return key;
    }
    if (order == LineOrder::Random) { key.length = mixed(index^options.randomSeed); return key; }
    if (order == LineOrder::Locale) {
        // Cache a collator per worker/options, rather than allocating one for each line/run head.
        thread_local LineSortOptions current;
        thread_local std::unique_ptr<icu::Collator> collator;
        if (!collator || current.locale != options.locale || current.caseSensitive != options.caseSensitive ||
            current.digitsAsNumbers != options.digitsAsNumbers || current.ignoreDiacritics != options.ignoreDiacritics ||
            current.ignoreSymbols != options.ignoreSymbols) {
            UErrorCode status = U_ZERO_ERROR;
            collator.reset(icu::Collator::createInstance(options.locale.empty() ? icu::Locale::getDefault() :
                icu::Locale::createCanonical(options.locale.c_str()),status));
            if (U_FAILURE(status) || !collator) throw std::runtime_error("无法创建地区排序规则。");
            collator->setStrength(options.ignoreDiacritics ? icu::Collator::PRIMARY :
                options.caseSensitive ? icu::Collator::TERTIARY : icu::Collator::SECONDARY);
            collator->setAttribute(UCOL_CASE_LEVEL,options.ignoreDiacritics && options.caseSensitive ? UCOL_ON : UCOL_OFF,status);
            collator->setAttribute(UCOL_NUMERIC_COLLATION,options.digitsAsNumbers ? UCOL_ON : UCOL_OFF,status);
            collator->setAttribute(UCOL_ALTERNATE_HANDLING,options.ignoreSymbols ? UCOL_SHIFTED : UCOL_NON_IGNORABLE,status);
            if (U_FAILURE(status)) throw std::runtime_error("地区排序选项无效。");
            current = options;
        }
        const auto value = icu::UnicodeString::fromUTF8(input);
        const auto length = collator->getSortKey(value,nullptr,0);
        key.text.resize(length); collator->getSortKey(value,reinterpret_cast<uint8_t *>(key.text.data()),length);
        return key;
    }
    if (order == LineOrder::Length)
        key.length = std::count_if(input.begin(),input.end(),[](unsigned char c) { return (c&0xc0) != 0x80; });
    else key.text = order == LineOrder::Lexical || order == LineOrder::Integer ? input : unicodeFold(input);
    return key;
}
int compareTextLineKeys(const TextLineKey &a,const TextLineKey &b,LineOrder order,bool descending) {
    int cmp = 0;
    if (order == LineOrder::Decimal || order == LineOrder::DecimalComma) {
        if (a.empty != b.empty) cmp = a.empty ? -1 : 1;
        else if (!a.empty) cmp = a.numeric < b.numeric ? -1 : a.numeric > b.numeric ? 1 : 0;
    } else if (order == LineOrder::Length || order == LineOrder::Random) cmp = a.length < b.length ? -1 : a.length > b.length ? 1 : 0;
    else if (order == LineOrder::Natural || order == LineOrder::Integer) cmp = compareNatural(a.text,b.text,order == LineOrder::Integer);
    else cmp = a.text.compare(b.text);
    cmp = cmp < 0 ? -1 : cmp > 0 ? 1 : 0;
    return descending ? -cmp : cmp;
}
void sortTextLines(std::vector<std::string> &lines, LineOrder order, bool descending,const LineSortOptions &options,
    std::vector<size_t> *permutation) {
    auto configured = options;
    if (order == LineOrder::Random && !configured.randomSeed) configured.randomSeed = lineRandomSeed();
    std::vector<TextLineKey> keys; keys.reserve(lines.size());
    for (size_t n = 0;n < lines.size();++n) {
        auto key = textLineKey(lines[n],order,configured,n);
        if ((order == LineOrder::Decimal || order == LineOrder::DecimalComma) && !key.valid)
            throw std::runtime_error("第 "+std::to_string(n+1)+" 行无法转换为小数，文档保留。");
        keys.push_back(std::move(key));
    }
    std::vector<size_t> indices(lines.size()); std::iota(indices.begin(),indices.end(),0);
    std::stable_sort(indices.begin(),indices.end(),[&](size_t a,size_t b) {
        return compareTextLineKeys(keys[a],keys[b],order,descending) < 0;
    });
    std::vector<std::string> sorted; sorted.reserve(lines.size());
    if (permutation) *permutation = indices;
    for (auto i : indices) sorted.push_back(std::move(lines[i]));
    lines = std::move(sorted);
}
std::string editorDateTime(bool longDate,bool custom,bool reverse,const std::string &pattern,double milliseconds) {
    initializeIcuData();
    if (milliseconds < 0) milliseconds = icu::Calendar::getNow();
    UErrorCode status = U_ZERO_ERROR;
    if (custom) {
        std::string result;
        bool quoted = false;
        for (size_t n = 0;n < pattern.size();) {
            const char token = pattern[n];
            if (token == '\'') {
                if (n+1 < pattern.size() && pattern[n+1] == '\'') { result += '\''; n += 2; }
                else { quoted = !quoted; ++n; }
                continue;
            }
            if (quoted || std::string("dygMhmsHt").find(token) == std::string::npos) { result += token; ++n; continue; }
            size_t end = n+1; while (end < pattern.size() && pattern[end] == token) ++end;
            const auto count = end-n;
            std::string mapped(count,token);
            if (token == 'd' && count >= 3) mapped.assign(count >= 4 ? 4 : 3,'E');
            if (token == 'g') mapped = "G";
            if (token == 't') mapped = "a";
            if (token == 'y' && count == 1) mapped = "yy";
            icu::SimpleDateFormat format(icu::UnicodeString::fromUTF8(mapped),status);
            if (U_FAILURE(status)) throw std::runtime_error("自定义日期格式无效。");
            icu::UnicodeString value; format.format(milliseconds,value);
            if (token == 't' && count == 1) value = value.tempSubStringBetween(0,value.moveIndex32(0,1));
            if (token == 'y' && count == 1 && value.length() > 1 && value.charAt(0) == '0') value.remove(0,1);
            value.toUTF8String(result); n = end;
        }
        return result;
    }
    std::unique_ptr<icu::DateFormat> date(icu::DateFormat::createDateInstance(longDate ? icu::DateFormat::kLong : icu::DateFormat::kShort));
    std::unique_ptr<icu::DateFormat> time(icu::DateFormat::createTimeInstance(icu::DateFormat::kShort));
    icu::UnicodeString d,t; date->format(milliseconds,d); time->format(milliseconds,t);
    std::string ds,ts; d.toUTF8String(ds); t.toUTF8String(ts);
    return reverse ? ds+" "+ts : ts+" "+ds;
}

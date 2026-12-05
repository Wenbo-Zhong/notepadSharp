#pragma once
#include "NativeLanguage.h"
#include "TextStatistics.h"
#include "SummaryFileTimes.h"

inline std::string summaryNumber(uint64_t number) {
    auto value = std::to_string(number);
    for (size_t position = value.size();position > 3;) { position -= 3; value.insert(position,","); }
    return value;
}
// The original non-UTF-8 summary uses internal bytes minus EOL-mode line bytes;
// UTF-16/32 selected-character totals additionally multiply that value by two.
inline bool originalSummaryUsesUtf8(const std::string &encoding,bool charset = false) {
    // Both detected and explicit original charset loaders set uniUTF8_NoBOM.
    return charset || TextEncoding::codecName(encoding) == "UTF-8";
}
inline TextStatistics originalSummaryStatistics(TextStatistics stats,const std::string &encoding,bool crlf,bool charset = false) {
    const auto codec = TextEncoding::codecName(encoding);
    if (originalSummaryUsesUtf8(encoding,charset)) {
        if (stats.summarySelectedKnown) stats.selectedCharacters = stats.summarySelectedCharacters;
        return stats;
    }
    const uint64_t eolBytes = crlf ? 2 : 1;
    const auto lineBytes = (stats.lines-1)*eolBytes;
    stats.characters = stats.utf8Bytes > lineBytes ? stats.utf8Bytes-lineBytes : 0;
    stats.selectedCharacters = stats.selectedUtf8Bytes-stats.selectedLineBreaks*eolBytes;
    if (!charset && (codec.compare(0,6,"UTF-16") == 0 || codec.compare(0,6,"UTF-32") == 0))
        stats.selectedCharacters *= 2;
    return stats;
}
inline NativeMessage documentSummary(const EditorSettings &settings,const std::string &path,const TextStatistics &statistics,
    const std::string &encoding = "UTF-8",bool crlf = false,bool charset = false) {
    const auto stats = originalSummaryStatistics(statistics,encoding,crlf,charset);
    NativeMessage message{nativeMiscString(settings,"summary","文档统计"),{},nativeInterfaceRightToLeft(settings)};
    const auto field = [&](const char *key,const char *fallback,uint64_t value) {
        message.body += nativeMiscString(settings,key,fallback)+summaryNumber(value)+"\n";
    };
    const auto times = summaryFileTimes(path);
    if (times.exists) {
        message.body += nativeMiscString(settings,"summary-filepath","完整文件路径：")+path+"\n";
        message.body += nativeMiscString(settings,"summary-filecreatetime","创建时间：")+times.created+"\n";
        message.body += nativeMiscString(settings,"summary-filemodifytime","修改时间：")+times.modified+"\n";
    }
    field("summary-nbchar","字符数（不含换行）：",stats.characters);
    field("summary-nbword","单词数：",stats.words);
    field("summary-nbline","行数：",stats.lines);
    field("summary-nbbyte","文档长度：",stats.utf8Bytes);
    message.body += summaryNumber(stats.selectedCharacters)+nativeMiscString(settings,"summary-nbsel1"," 个选中字符（")+
        summaryNumber(stats.selectedUtf8Bytes)+nativeMiscString(settings,"summary-nbsel2"," 字节），分布于 ")+
        summaryNumber(stats.selectedRanges)+nativeMiscString(settings,"summary-nbrange"," 个选区");
    return message;
}

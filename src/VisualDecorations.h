#pragma once
#include "Settings.h"
#include "DiskDocument.h"
#include "Scintilla.h"
#include <functional>
#include <sstream>
#include "StreamArtifacts.h"
#include <thread>
#include <atomic>

using DecorationSend = std::function<intptr_t(unsigned,uintptr_t,intptr_t)>;
struct DecorationView { int document = 0; DecorationSend send; };
struct DecorationRange { uint64_t begin = 0,end = 0; };
struct MarkupDecoration { std::vector<DecorationRange> tags,attributes; };
class MarkupJob {
    std::thread worker_;
    std::atomic<bool> done_{false};
public:
    DiskDocument::Progress progress;
    MarkupDecoration result;
    uint64_t origins[2]{};
    std::string error;
    MarkupJob(std::shared_ptr<const StreamArtifacts::PrintSnapshot> source,uint64_t rawCaret,
        uint64_t firstOrigin,uint64_t secondOrigin,bool sensitive,bool nonHtml,ResourceLimits limits);
    ~MarkupJob();
    bool done() const { return done_; }
};
constexpr int SmartIndicator = 26, TagIndicator = 27, AttributeIndicator = 28, UrlIndicator = 29;
std::vector<DecorationRange> clickableUrls(const std::string &text,const std::string &schemes);
std::string internetSearchUrl(const std::string &selection,const EditorSettings &settings);
// Streaming UTF-8 parser: memory depends on tag nesting/attributes, never on document size.
bool matchMarkup(const TextEncoding::ByteReader &read,uint64_t size,uint64_t caret,bool caseSensitive,
    bool nonHtml,MarkupDecoration &result,DiskDocument::Progress &progress,std::string &error,
    const ResourceLimits &limits = {});
std::string smartSelection(const DecorationSend &send,const EditorSettings &settings,bool findWholeWord);
void highlightVisibleWord(const DecorationSend &send,const std::string &word,bool matchCase,bool wholeWord);
void highlightVisibleUrls(const DecorationSend &send,const EditorSettings &settings,bool clear = true);
void renderMarkup(const DecorationSend &send,const MarkupDecoration &result,bool attributes,uint64_t origin = 0);
inline void clearDecoration(const DecorationSend &send,int indicator) {
    send(SCI_SETINDICATORCURRENT,indicator,0);
    send(SCI_INDICATORCLEARRANGE,0,send(SCI_GETLENGTH,0,0));
}
inline bool markupLanguage(const std::string &language) {
    return language == "html" || language == "xml" || language == "php" || language == "asp" || language == "jsp";
}
inline void configureDecorations(const DecorationSend &send,const EditorSettings &s) {
    for (const auto &entry : {std::pair<int,int>{SmartIndicator,0x60b040},{TagIndicator,0xa0a000},{AttributeIndicator,0xb0a060}}) {
        send(SCI_INDICSETSTYLE,entry.first,INDIC_ROUNDBOX);
        send(SCI_INDICSETFORE,entry.first,themeIndicatorColour(s,entry.first,entry.second));
        send(SCI_INDICSETALPHA,entry.first,60); send(SCI_INDICSETOUTLINEALPHA,entry.first,150);
    }
    send(SCI_INDICSETSTYLE,UrlIndicator,s.urlStyle == 1 || s.urlStyle == 3 ? INDIC_HIDDEN : INDIC_PLAIN);
    send(SCI_INDICSETHOVERSTYLE,UrlIndicator,s.urlStyle == 3 || s.urlStyle == 4 ? INDIC_FULLBOX : INDIC_EXPLORERLINK);
    int fore = 0xc06020,hover = fore;
    for (const auto &style : s.styles) if (style.lexer == "*" && style.foreground >= 0) {
        if (style.name == "URL hovered") hover = style.foreground;
        if (style.name == "URL") fore = style.foreground;
    }
    send(SCI_INDICSETFORE,UrlIndicator,fore); send(SCI_INDICSETHOVERFORE,UrlIndicator,hover);
    send(SCI_INDICSETALPHA,UrlIndicator,70);
}

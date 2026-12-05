#pragma once
#include "DiskSyntax.h"

struct DiskBraceResult { bool found = false; uint64_t brace = 0,match = 0; };

// Match the same brace kind and lexer style, as Scintilla Document::BraceMatch
// does after the whole document has been styled. Positions are UTF-8 bytes.
inline bool matchDiskBrace(const StreamArtifacts::PrintSnapshot &source,const DiskSyntax *syntax,
    uint64_t caret,DiskBraceResult &output,DiskDocument::Progress &progress,std::string &error) {
    error.clear();
    if (caret > source.size() || (syntax && syntax->source().get() != &source)) {
        error = "括号匹配快照或坐标不一致。"; return false;
    }
    DiskBraceResult result;
    auto cancelled = [&] {
        if (progress.cancel) { error = "已取消全文括号匹配。"; return true; }
        return false;
    };
    auto opposite = [](char c) -> char {
        switch (c) {
        case '(': return ')'; case ')': return '('; case '[': return ']'; case ']': return '[';
        case '{': return '}'; case '}': return '{'; case '<': return '>'; case '>': return '<';
        default: return 0;
        }
    };
    if (cancelled()) return false;
    std::string bytes,styles;
    for (int attempt = 0;attempt < 2;++attempt) {
        if (attempt && !caret) break;
        const uint64_t brace = attempt ? caret-1 : caret;
        char kind = 0,seek = 0; unsigned char style = 0;
        if (brace == source.size()) continue;
        if (!source.window(brace,4,bytes,error)) return false;
        if (bytes.empty() || !(seek = opposite(bytes[0]))) continue;
        kind = bytes[0];
        if (syntax) {
            if (!syntax->styles(brace,1,styles,error)) return false;
            style = static_cast<unsigned char>(styles[0]);
        }
        const bool forward = kind == '(' || kind == '[' || kind == '{' || kind == '<';
        uint64_t position = forward ? brace+1 : brace;
        uint64_t depth = 1;
        while (forward ? position < source.size() : position > 0) {
            if (cancelled()) return false;
            const auto begin = forward ? position : position > DiskDocument::PageBytes ? position-DiskDocument::PageBytes : 0;
            const auto length = static_cast<size_t>(forward ? std::min<uint64_t>(DiskDocument::PageBytes,source.size()-begin) : position-begin);
            // Four extra bytes keep the scan's trailing byte despite decoder trimming.
            if (!source.window(begin,length+4,bytes,error) || bytes.size() < length) {
                if (error.empty()) error = "括号匹配读取不完整。"; return false;
            }
            bytes.resize(length);
            if (syntax && !syntax->styles(begin,length,styles,error)) return false;
            for (size_t n = 0;n < length;++n) {
                const auto i = forward ? n : length-1-n;
                if (syntax && static_cast<unsigned char>(styles[i]) != style) continue;
                if (bytes[i] == kind) ++depth;
                else if (bytes[i] == seek && !--depth) {
                    if (cancelled()) return false;
                    result = {true,brace,begin+i}; output = result; return true;
                }
            }
            position = forward ? begin+length : begin; progress.bytes += length;
        }
    }
    output = result; return true;
}

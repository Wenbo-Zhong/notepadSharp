#include "DiskDocument.h"
#include "DiskTransforms.h"
#include "CaseConversion.h"
#include "NativeCase.h"
#include "LineTransforms.h"
#include "DocumentTools.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
struct Record {
    uint64_t index = 0;
    std::string text, eol;
    TextLineKey key;
};
class Scratch {
    fs::path root_;
    unsigned serial_ = 0;
public:
    explicit Scratch(const std::string &directory) {
        root_ = fs::u8path(directory)/("lines-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        if (!fs::create_directory(root_)) throw std::runtime_error("无法创建文本处理临时目录。");
    }
    ~Scratch() { std::error_code ec; fs::remove_all(root_,ec); }
    fs::path next() { return root_/std::to_string(++serial_); }
};
void check(DiskDocument::Progress &progress) {
    if (progress.cancel) throw std::runtime_error("文本处理已取消，文档保留。");
}
void store(std::ostream &out,const Record &record) {
    const uint64_t header[] = {record.index,record.text.size(),record.eol.size()};
    out.write(reinterpret_cast<const char *>(header),sizeof(header));
    out.write(record.text.data(),record.text.size()); out.write(record.eol.data(),record.eol.size());
    if (!out) throw std::runtime_error("文本处理临时文件写入失败。");
}
bool fetch(std::istream &in,Record &record,size_t limit) {
    uint64_t header[3];
    in.read(reinterpret_cast<char *>(header),sizeof(header));
    if (!in.gcount() && in.eof()) return false;
    if (!in || header[1] > limit || header[2] > 2) throw std::runtime_error("文本处理临时文件损坏。");
    record.index = header[0]; record.text.resize(static_cast<size_t>(header[1])); record.eol.resize(static_cast<size_t>(header[2]));
    in.read(record.text.data(),record.text.size()); in.read(record.eol.data(),record.eol.size());
    if (!in) throw std::runtime_error("文本处理临时文件读取失败。");
    return true;
}
void close(std::ofstream &out) {
    out.close();
    if (!out) throw std::runtime_error("文本处理临时文件关闭失败。");
}
// Stable external merge sort. Only two run heads are decoded at once.
fs::path sorted(const fs::path &source,Scratch &scratch,LineOrder order,bool descending,bool byIndex,
                const DiskTransformRequest &request,DiskDocument::Progress &progress) {
    std::vector<fs::path> runs;
    auto options = request.sortOptions;
    if (order == LineOrder::Random && !options.randomSeed) options.randomSeed = lineRandomSeed();
    auto prepare = [&](Record &r) {
        if (byIndex) return;
        r.key = textLineKey(r.text,order,options,r.index);
        if ((order == LineOrder::Decimal || order == LineOrder::DecimalComma) && !r.key.valid)
            throw std::runtime_error("第 "+std::to_string(r.index+1)+" 行无法转换为小数，文档保留。");
    };
    size_t comparisons = 0;
    auto less = [&](const Record &a,const Record &b) {
        if (!(++comparisons%4096)) check(progress);
        if (byIndex) return descending ? a.index > b.index : a.index < b.index;
        const auto cmp = compareTextLineKeys(a.key,b.key,order,descending);
        return cmp ? cmp < 0 : a.index < b.index;
    };
    std::ifstream input(source,std::ios::binary);
    if (!input) throw std::runtime_error("无法读取行排序输入。");
    bool eof = false;
    while (!eof) {
        check(progress);
        std::vector<Record> batch; size_t used = 0;
        while (used < request.runBytes && batch.size() < 65536) {
            Record r;
            if (!fetch(input,r,request.maxLineBytes)) { eof = true; break; }
            prepare(r);
            used += sizeof(Record)+r.text.size()+r.key.text.size()+r.key.digits.size();
            batch.push_back(std::move(r));
        }
        if (batch.empty()) break;
        if (runs.size() >= 65536) throw std::runtime_error("外部排序超过 65536 个初始段，请增加排序内存预算。");
        std::sort(batch.begin(),batch.end(),less);
        const auto path = scratch.next(); std::ofstream out(path,std::ios::binary);
        for (const auto &r : batch) { check(progress); store(out,r); }
        close(out); runs.push_back(path);
    }
    input.close();
    if (runs.empty()) { const auto path = scratch.next(); std::ofstream out(path,std::ios::binary); close(out); return path; }
    while (runs.size() > 1) {
        std::vector<fs::path> next;
        for (size_t i = 0;i < runs.size();i += 2) {
            check(progress);
            if (i+1 == runs.size()) { next.push_back(runs[i]); continue; }
            std::ifstream a(runs[i],std::ios::binary),b(runs[i+1],std::ios::binary);
            if (!a || !b) throw std::runtime_error("无法读取排序段。");
            Record ra,rb; bool hasA = fetch(a,ra,request.maxLineBytes),hasB = fetch(b,rb,request.maxLineBytes);
            if (hasA) prepare(ra);
            if (hasB) prepare(rb);
            const auto path = scratch.next(); std::ofstream out(path,std::ios::binary);
            while (hasA || hasB) {
                check(progress);
                const bool takeA = !hasB || (hasA && less(ra,rb));
                auto &r = takeA ? ra : rb; store(out,r);
                auto &has = takeA ? hasA : hasB;
                has = fetch(takeA ? a : b,r,request.maxLineBytes);
                if (has) prepare(r);
            }
            close(out); a.close(); b.close();
            fs::remove(runs[i]); fs::remove(runs[i+1]); next.push_back(path);
        }
        runs = std::move(next);
    }
    return runs.front();
}
void utf8(std::string &s,uint32_t cp) {
    if (cp < 0x80) s += static_cast<char>(cp);
    else if (cp < 0x800) { s += static_cast<char>(0xc0|(cp>>6)); s += static_cast<char>(0x80|(cp&63)); }
    else if (cp < 0x10000) {
        s += static_cast<char>(0xe0|(cp>>12)); s += static_cast<char>(0x80|((cp>>6)&63)); s += static_cast<char>(0x80|(cp&63));
    } else {
        s += static_cast<char>(0xf0|(cp>>18)); s += static_cast<char>(0x80|((cp>>12)&63));
        s += static_cast<char>(0x80|((cp>>6)&63)); s += static_cast<char>(0x80|(cp&63));
    }
}
bool toolOperation(Command command,DocumentTools::Operation &op) {
    using Op = DocumentTools::Operation;
    switch (command) {
    case CmdFormatJson: op = Op::Json; return true;
    case CmdFormatXml: op = Op::Xml; return true;
    case CmdFormatJavascript: op = Op::Javascript; return true;
    case CmdBase64Encode: op = Op::Base64Encode; return true;
    case CmdBase64Decode: op = Op::Base64Decode; return true;
    case CmdUrlEncode: op = Op::UrlEncode; return true;
    case CmdUrlDecode: op = Op::UrlDecode; return true;
    default: return false;
    }
}
}
bool diskTransformCommand(Command command) {
    if (selectionCaseCommand(command) || streamCommentCommand(command)) return true;
    if (lineTransformCommand(command)) return true;
    DocumentTools::Operation op;
    if (toolOperation(command,op)) return true;
    switch (command) {
    case CmdUpperCase: case CmdLowerCase: case CmdEolCRLF: case CmdEolLF: case CmdEolCR:
    case CmdDuplicateLine: case CmdDeleteLine: case CmdMoveLineUp: case CmdMoveLineDown: return true;
    default: return false;
    }
}
bool DiskDocument::transform(const DiskTransformRequest &request,Match &outputRange,Progress &progress,std::string &error) {
    error.clear(); outputRange = {};
    try {
        check(progress);
        if ((!request.column && !diskTransformCommand(request.command)) || binary_ ||
            request.begin > request.end || request.end > size_ || !request.maxLineBytes ||
            request.maxLineBytes > 256*1024*1024 || !request.runBytes || request.runBytes > 256*1024*1024 ||
            request.tabWidth < 1 || request.tabWidth > 256 ||
            (request.eol != "\r\n" && request.eol != "\r" && request.eol != "\n")) {
            error = "文本处理参数无效，文档保留。"; return false;
        }
        Match range{std::max(contentStart(),request.begin),std::max(contentStart(),request.end)};
        const auto command = request.column ? CmdColumnEditor : request.command;
        const bool originalColumn = request.column && request.insertion.original;
        const bool hasSelection = range.begin != range.end;
        const bool convertEol = command == CmdEolCRLF || command == CmdEolLF || command == CmdEolCR;
        const bool changeCase = selectionCaseCommand(command);
        const bool duplicate = command == CmdDuplicateLine;
        const bool deleteLine = command == CmdDeleteLine;
        const bool moveLine = command == CmdMoveLineUp || command == CmdMoveLineDown;
        const auto inputSize = size_;
        DocumentTools::Operation op; const bool tool = toolOperation(command,op);
        Location first,last,at;
        if (!location(range.begin,first,progress,error) || !location(range.end,last,progress,error) ||
            first.byte != range.begin || last.byte != range.end) {
            if (error.empty()) error = "选区边界截断了编码字符。";
            return false;
        }
        if (changeCase && !hasSelection) { outputRange = range; return true; }
        if (originalColumn) {
            const auto caret = request.caret == UINT64_MAX ? request.end : request.caret;
            if (caret > size_ || !location(std::max(contentStart(),caret),first,progress,error) ||
                !linePosition(first.line,1,at,progress,error)) return false;
            range = {at.byte,size_}; last.line = lineCount_;
        }
        if (request.column && !originalColumn && last.line > first.line && last.column == 1 && hasSelection) --last.line;
        if (originalColumn) {}
        else if (command == CmdTrimTrailing || convertEol || (!hasSelection && (tool || (!request.column && !duplicate && !deleteLine && !moveLine && !lineCommentCommand(command) && !streamCommentCommand(command)))))
            range = {contentStart(),size_};
        else if ((lineTransformCommand(command) || request.column || (duplicate && !hasSelection)) &&
                 !(request.column && first.line == last.line)) {
            if (!request.column && last.line > first.line && last.column == 1 && hasSelection) --last.line;
            if (!linePosition(first.line,1,at,progress,error)) return false;
            range.begin = at.byte;
            if (last.line >= lineCount_) range.end = size_;
            else {
                if (!linePosition(last.line+1,1,at,progress,error)) return false;
                range.end = at.byte;
            }
        }
        auto copy = [&](uint64_t begin,uint64_t end,const FileByteSink &sink,std::string &failure) {
            while (begin < end) {
                check(progress); std::string bytes;
                if (!read(begin,static_cast<size_t>(std::min<uint64_t>(PageBytes,end-begin)),bytes,failure) ||
                    !sink(bytes.data(),bytes.size())) return false;
                begin += bytes.size(); progress.bytes = begin;
            }
            return true;
        };
        if (convertEol) {
            std::vector<DiskChangeHistory::Edit> changes;
            std::string cr,lf,eol;
            const std::string ending = command == CmdEolCRLF ? "\r\n" : command == CmdEolCR ? "\r" : "\n";
            if (!encodeDiskFragment("\r",encoding_,cr,error) || !encodeDiskFragment("\n",encoding_,lf,error) ||
                !encodeDiskFragment(ending,encoding_,eol,error)) return false;
            int64_t rawDelta = 0,textDelta = 0;
            auto edit = [&](uint64_t raw,uint64_t removed,uint64_t inserted,uint64_t text,uint64_t textRemoved,uint64_t textInserted) {
                changes.push_back({uint64_t(int64_t(raw)+rawDelta),removed,inserted,
                    uint64_t(int64_t(text)+textDelta),textRemoved,textInserted});
                rawDelta += int64_t(inserted)-int64_t(removed);
                textDelta += int64_t(textInserted)-int64_t(textRemoved);
            };
            const bool ok = rewrite([&](const FileByteSink &sink,std::string &failure) {
                uint64_t copied = 0,textPosition = 0,pendingRaw = 0,pendingEnd = 0,pendingText = 0;
                bool pending = false,emitted = true;
                auto convert = [&](uint64_t begin,uint64_t end,uint64_t text,int kind) {
                    if (!copy(copied,begin,sink,failure) || !sink(eol.data(),eol.size())) return false;
                    copied = end;
                    // Document::ConvertLineEnds inserts before deleting for CR/LF
                    // substitutions. These are distinct native undo actions.
                    if (kind == 2) {
                        if (ending == "\r") edit(begin+cr.size(),lf.size(),0,text+1,1,0);
                        else if (ending == "\n") edit(begin,cr.size(),0,text,1,0);
                    } else if (kind == 0) {
                        if (ending == "\r\n") edit(begin+cr.size(),0,lf.size(),text+1,0,1);
                        else if (ending == "\n") {
                            edit(begin,0,lf.size(),text,0,1); edit(begin,cr.size(),0,text,1,0);
                        }
                    } else if (ending == "\r\n" || ending == "\r") {
                        edit(begin,0,cr.size(),text,0,1);
                        if (ending == "\r") edit(begin,lf.size(),0,text,1,0);
                    }
                    return true;
                };
                const bool scanned = TextEncoding::scan([&](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); },
                    inputSize,contentStart(),encoding_,[&](uint32_t cp,uint64_t begin,uint64_t end) {
                        const auto position = textPosition;
                        textPosition += cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
                        if (pending) {
                            pending = false;
                            if (cp == '\n') { emitted = convert(pendingRaw,end,pendingText,2); return emitted; }
                            if (!(emitted = convert(pendingRaw,pendingEnd,pendingText,0))) return false;
                        }
                        if (cp == '\r') { pending = true; pendingRaw = begin; pendingEnd = end; pendingText = position; }
                        else if (cp == '\n') emitted = convert(begin,end,position,1);
                        return emitted;
                    },[&] { return progress.cancel.load(); },failure);
                return scanned && emitted && (!pending || convert(pendingRaw,pendingEnd,pendingText,0)) &&
                    copy(copied,inputSize,sink,failure);
            },progress,error,{},&changes);
            if (ok) outputRange = {contentStart(),size_};
            return ok;
        }
        if (deleteLine || moveLine) {
            auto point = [&](uint64_t line,uint64_t column,uint64_t &byte) {
                if (!linePosition(line,column,at,progress,error)) return false;
                byte = at.byte; return true;
            };
            if (deleteLine) {
                Location caret;
                if (!location(request.caret == UINT64_MAX ? range.end : request.caret,caret,progress,error) ||
                    !point(caret.line,1,range.begin)) return false;
                range.end = inputSize;
                if (caret.line < lineCount_ && !point(caret.line+1,1,range.end)) return false;
                auto remap = [&](uint64_t p) { return p <= range.begin ? p : p < range.end ? range.begin : p-(range.end-range.begin); };
                outputRange = {remap(request.begin),remap(request.end)};
                if (range.begin == range.end) return true;
                std::vector<DiskChangeHistory::Edit> changes{{range.begin,range.end-range.begin,0}};
                return rewrite([&](const FileByteSink &sink,std::string &failure) {
                    return copy(0,range.begin,sink,failure) && copy(range.end,inputSize,sink,failure);
                },progress,error,{},&changes);
            }
            uint64_t begin = 0,end = range.end,endStart = 0;
            if (!point(first.line,1,begin) || !point(last.line,1,endStart)) return false;
            bool appendEol = false;
            if (range.end > endStart || begin == range.end) {
                end = inputSize;
                if (last.line < lineCount_ && !point(last.line+1,1,end)) return false;
                appendEol = last.line == lineCount_;
            }
            const bool down = command == CmdMoveLineDown;
            uint64_t finalStart = 0;
            if (!point(lineCount_,1,finalStart)) return false;
            outputRange = {request.begin,request.end};
            // Scintilla allows swapping the terminal empty line with its predecessor.
            const bool terminalEmpty = finalStart == inputSize;
            if ((!down && first.line == 1) || (down && end == inputSize && !terminalEmpty) ||
                (begin == end && !(!down && terminalEmpty && end == inputSize))) return true;
            std::string eol;
            if (!encodeDiskFragment(request.eol,encoding_,eol,error)) return false;
            uint64_t neighbour = 0,beforeEol = 0;
            const bool tailDown = down && end == finalStart;
            if (!down) {
                if (!point(first.line-1,1,neighbour) || !point(first.line-1,UINT64_MAX,beforeEol)) return false;
            } else if (tailDown) {
                Location boundary;
                if (!location(end,boundary,progress,error) || !point(boundary.line-1,UINT64_MAX,beforeEol)) return false;
            } else {
                Location boundary;
                if (!location(end,boundary,progress,error) || !point(boundary.line+1,1,neighbour)) return false;
            }
            std::vector<DiskChangeHistory::Edit> changes;
            uint64_t tBegin = 0,tEnd = 0,tNeighbour = 0,tBeforeEol = 0,tSize = 0;
            if (!utf8Position(begin,tBegin,progress,error) || !utf8Position(end,tEnd,progress,error) ||
                !utf8Position(neighbour,tNeighbour,progress,error) || !utf8Position(beforeEol,tBeforeEol,progress,error) ||
                !utf8Position(inputSize,tSize,progress,error)) return false;
            if (!down) {
                changes.push_back({appendEol ? beforeEol : begin,end-(appendEol ? beforeEol : begin),0,
                    appendEol ? tBeforeEol : tBegin,tEnd-(appendEol ? tBeforeEol : tBegin),0});
                changes.push_back({neighbour,0,end-begin,tNeighbour,0,tEnd-tBegin});
                if (appendEol) changes.push_back({neighbour+end-begin,0,eol.size(),tNeighbour+tEnd-tBegin,0,request.eol.size()});
            } else if (tailDown) {
                changes.push_back({beforeEol,end-beforeEol,0,tBeforeEol,tEnd-tBeforeEol,0});
                changes.push_back({begin,beforeEol-begin,0,tBegin,tBeforeEol-tBegin,0});
                changes.push_back({inputSize-(end-begin),0,eol.size(),tSize-(tEnd-tBegin),0,request.eol.size()});
                changes.push_back({inputSize-(end-begin)+eol.size(),0,beforeEol-begin,
                    tSize-(tEnd-tBegin)+request.eol.size(),0,tBeforeEol-tBegin});
            } else {
                changes.push_back({begin,end-begin,0,tBegin,tEnd-tBegin,0});
                changes.push_back({begin+neighbour-end,0,end-begin,tNeighbour-(tEnd-tBegin),0,tEnd-tBegin});
            }
            const bool ok = rewrite([&](const FileByteSink &sink,std::string &failure) {
                if (!down) {
                    return copy(0,neighbour,sink,failure) && copy(begin,end,sink,failure) &&
                        (!appendEol || sink(eol.data(),eol.size())) &&
                        copy(neighbour,appendEol ? beforeEol : begin,sink,failure) && copy(end,inputSize,sink,failure);
                }
                if (tailDown) {
                    return copy(0,begin,sink,failure) && copy(end,inputSize,sink,failure) &&
                        sink(eol.data(),eol.size()) && copy(begin,beforeEol,sink,failure);
                }
                return copy(0,begin,sink,failure) && copy(end,neighbour,sink,failure) &&
                    copy(begin,end,sink,failure) && copy(neighbour,inputSize,sink,failure);
            },progress,error,{},&changes);
            if (ok) {
                const auto start = !down ? neighbour : tailDown ? begin+inputSize-end+eol.size() : begin+neighbour-end;
                outputRange = {start,start+(!down ? end-begin+(appendEol ? eol.size() : 0) : tailDown ? beforeEol-begin : end-begin)};
            }
            return ok;
        }
        if (duplicate) {
            std::string insertedEol;
            if (!hasSelection) {
                if (!linePosition(first.line,UINT64_MAX,at,progress,error) ||
                    !encodeDiskFragment(request.eol,encoding_,insertedEol,error)) return false;
                range.end = at.byte;
            }
            uint64_t tBegin = 0,tEnd = 0;
            if (!utf8Position(range.begin,tBegin,progress,error) || !utf8Position(range.end,tEnd,progress,error)) return false;
            std::vector<DiskChangeHistory::Edit> changes;
            if (!insertedEol.empty()) changes.push_back({range.end,0,insertedEol.size(),tEnd,0,request.eol.size()});
            changes.push_back({range.end+insertedEol.size(),0,range.end-range.begin,
                tEnd+(hasSelection ? 0 : request.eol.size()),0,tEnd-tBegin});
            const bool ok = rewrite([&](const FileByteSink &sink,std::string &failure) {
                return copy(0,range.end,sink,failure) && sink(insertedEol.data(),insertedEol.size()) &&
                    copy(range.begin,range.end,sink,failure) &&
                    copy(range.end,inputSize,sink,failure);
            },progress,error,{},&changes);
            if (ok) outputRange = {range.end+insertedEol.size(),range.end+insertedEol.size()+range.end-range.begin};
            return ok;
        }
        if (changeCase) {
            uint64_t outputBytes = 0;
            bool changed = false;
            std::vector<DiskChangeHistory::Edit> changes;
            const bool ok = rewrite([&](const FileByteSink &sink,std::string &failure) {
                if (!copy(0,range.begin,sink,failure)) return false;
                std::string text;
                auto flush = [&] {
                    std::string bytes;
                    if (!encodeDiskFragment(text,encoding_,bytes,failure) || !sink(bytes.data(),bytes.size())) return false;
                    outputBytes += bytes.size(); text.clear(); return true;
                };
                bool emitted = true;
                CaseConversion conversion(command); uint32_t previous = 0; bool pending = false;
                auto emitCase = [&](uint32_t next) {
                    const auto mapped = conversion.map(previous,next);
                    changed = changed || mapped != previous;
                    utf8(text,mapped);
                    if (text.size() >= PageBytes) emitted = flush();
                };
                const bool scanned = TextEncoding::scan([&](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); },
                    range.end,range.begin,encoding_,[&](uint32_t cp,uint64_t,uint64_t end) {
                        if (command == CmdUpperCase || command == CmdLowerCase) {
                            const auto mapped = nativeCaseMapping(cp,command == CmdUpperCase);
                            if (mapped && *mapped) text += mapped;
                            else utf8(text,cp);
                        } else {
                            if (pending) emitCase(cp);
                            previous = cp; pending = true;
                        }
                        progress.bytes = end;
                        if (text.size() >= PageBytes) emitted = flush();
                        return emitted;
                    },[&] { return progress.cancel.load(); },failure);
                if (scanned && pending && emitted) emitCase(0);
                if (!scanned || !emitted || !flush() || !copy(range.end,inputSize,sink,failure)) return false;
                if (changed) changes.push_back({range.begin,range.end-range.begin,outputBytes});
                return true;
            },progress,error,{},command == CmdUpperCase || command == CmdLowerCase ? nullptr : &changes);
            if (ok) outputRange = {range.begin,range.begin+outputBytes};
            return ok;
        }
        if (streamCommentCommand(command)) {
            const auto syntax = request.comments.value_or(commentSyntax(request.lexer,request.custom.get(),request.language));
            if (syntax.open.empty() || syntax.close.empty()) {
                if (syntax.line.empty()) { error = "当前语言未定义注释符号。"; return false; }
                auto fallback = request;
                fallback.command = command == CmdStreamComment ? CmdCommentLine : CmdUncommentLine;
                return transform(fallback,outputRange,progress,error);
            }
            struct Edit { uint64_t begin,end; std::string text; };
            std::vector<Edit> edits;
            std::string open,close,space;
            if (!encodeDiskFragment(syntax.open,encoding_,open,error) ||
                !encodeDiskFragment(syntax.close,encoding_,close,error) ||
                !encodeDiskFragment(" ",encoding_,space,error)) return false;
            if (command == CmdStreamComment) {
                if (!hasSelection) {
                    if (!linePosition(first.line,1,at,progress,error)) return false;
                    range.begin = at.byte;
                    if (!linePosition(first.line,UINT64_MAX,at,progress,error)) return false;
                    range.end = at.byte;
                    uint64_t indent = range.begin;
                    if (!TextEncoding::scan([&](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); },
                        range.end,range.begin,encoding_,[&](uint32_t cp,uint64_t,uint64_t e) {
                            if (cp != ' ' && cp != '\t') return false;
                            indent = e; return true;
                        },[&] { return progress.cancel.load(); },error) && !error.empty()) return false;
                    range.begin = indent;
                }
                edits = {{range.begin,range.begin,open+space},{range.end,range.end,space+close}};
            } else {
                for (uint64_t pos = contentStart();pos <= range.end;) {
                    uint64_t a,b;
                    if (!find(open,pos,a,progress,error) || !error.empty()) return false;
                    if (a == UINT64_MAX || a > range.end) break;
                    if (!find(close,a+open.size(),b,progress,error) || !error.empty()) return false;
                    if (b == UINT64_MAX) break;
                    pos = b+close.size();
                    if (pos < range.begin || (hasSelection && a == range.end)) continue;
                    auto openEnd = a+open.size(),closeBegin = b; std::string bytes;
                    if (openEnd+space.size() <= b && read(openEnd,space.size(),bytes,error) && bytes == space) openEnd += space.size();
                    if (closeBegin >= openEnd+space.size() && read(closeBegin-space.size(),space.size(),bytes,error) && bytes == space) closeBegin -= space.size();
                    if (!error.empty()) return false;
                    edits.push_back({a,openEnd,{}}); edits.push_back({closeBegin,pos,{}});
                    if (edits.size() > static_cast<size_t>(request.resources.selectionCount)*2) {
                        error = "块注释数量超过选区资源预算，文档保留。"; return false;
                    }
                }
            }
            auto mapped = [&](uint64_t p,bool left) {
                int64_t delta = 0;
                for (const auto &e : edits) {
                    if (p < e.begin || (left && p == e.begin && e.begin == e.end)) break;
                    if (p < e.end) return uint64_t(int64_t(e.begin)+delta);
                    delta += int64_t(e.text.size())-int64_t(e.end-e.begin);
                }
                return uint64_t(int64_t(p)+delta);
            };
            if (edits.empty()) { outputRange = range; return true; }
            std::vector<DiskChangeHistory::Edit> changes;
            for (auto it = edits.rbegin();it != edits.rend();++it)
                changes.push_back({it->begin,it->end-it->begin,it->text.size()});
            const bool ok = rewrite([&](const FileByteSink &sink,std::string &failure) {
                uint64_t pos = 0;
                for (const auto &e : edits) {
                    if (!copy(pos,e.begin,sink,failure) || !sink(e.text.data(),e.text.size())) return false;
                    pos = e.end;
                }
                return copy(pos,inputSize,sink,failure);
            },progress,error,{},&changes);
            if (ok) outputRange = {mapped(range.begin,false),mapped(range.end,true)};
            return ok;
        }
        if (tool || (request.column && !originalColumn && first.line == last.line)) {
            std::string text;
            if (!TextEncoding::scan([&](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); },
                range.end,range.begin,encoding_,[&](uint32_t cp,uint64_t,uint64_t end) {
                    utf8(text,cp); progress.bytes = end;
                    if (text.size() > ResourceLimits::mib(request.resources.toolInputMiB)) throw std::runtime_error("该文本工具的选区超过资源限额。");
                    return true;
                },[&] { return progress.cancel.load(); },error)) return false;
            std::string output,bytes;
            if (tool) {
                if (!DocumentTools::transform(op,text,request.tabWidth,output,error,request.resources)) return false;
                if (command == CmdFormatJson || command == CmdFormatXml || command == CmdFormatJavascript) {
                    std::string adapted;
                    for (char ch : output) { if (ch == '\n') adapted += request.eol; else adapted += ch; }
                    output = std::move(adapted);
                }
            } else {
                const auto &c = request.insertion;
                ColumnSequence sequence;
                if (c.cancelled || c.text.size() > ResourceLimits::mib(request.resources.selectionTextMiB) ||
                    !sequence.prepare(c,1,error) || !sequence.text(0,output,error)) return false;
            }
            if (!encodeDiskFragment(output,encoding_,bytes,error)) return false;
            std::vector<DiskChangeHistory::Edit> changes;
            if (text != output) changes.push_back({range.begin,range.end-range.begin,bytes.size()});
            const bool ok = rewrite([&](const FileByteSink &sink,std::string &failure) {
                return copy(0,range.begin,sink,failure) && sink(bytes.data(),bytes.size()) && copy(range.end,inputSize,sink,failure);
            },progress,error,{},&changes);
            if (ok) outputRange = {range.begin,range.begin+bytes.size()};
            return ok;
        }
        Scratch scratch(directory_);
        auto records = scratch.next(); std::ofstream spool(records,std::ios::binary);
        Record record; uint64_t count = 0; bool finalEol = false;
        const auto syntax = request.comments.value_or(commentSyntax(request.lexer,request.custom.get(),request.language));
        if (lineCommentCommand(command) && syntax.line.empty() && syntax.open.empty()) { error = "当前语言未定义注释符号。"; return false; }
        auto emit = [&] {
            check(progress); record.index = count++;
            store(spool,record); finalEol = !record.eol.empty(); record.text.clear(); record.eol.clear();
        };
        if (!TextEncoding::scan([&](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); },
            range.end,range.begin,encoding_,[&](uint32_t cp,uint64_t,uint64_t end) {
                progress.bytes = end;
                if (record.eol == "\r") {
                    if (cp == '\n') { record.eol += '\n'; emit(); return true; }
                    emit();
                }
                if (cp == '\r') record.eol = "\r";
                else if (cp == '\n') { record.eol = "\n"; emit(); }
                else utf8(record.text,cp);
                if (record.text.size() > request.maxLineBytes) throw std::runtime_error("单行超过文本处理内存预算，文档保留。");
                return true;
            },[&] { return progress.cancel.load(); },error)) return false;
        if (!record.text.empty() || !record.eol.empty()) emit();
        if (originalColumn && (!count || finalEol)) emit(); // Include the document's final empty line.
        close(spool);
        if (!count) { outputRange = range; return true; }
        LineOrder order; bool descending;
        if (lineSortOrder(command,order,descending))
            records = sorted(records,scratch,order,descending,false,request,progress);
        else if (command == CmdReverseLines)
            records = sorted(records,scratch,LineOrder::Lexical,true,true,request,progress);
        else if (command == CmdUniqueLines) {
            records = sorted(records,scratch,LineOrder::Lexical,false,false,request,progress);
            const auto unique = scratch.next(); std::ofstream out(unique,std::ios::binary);
            std::ifstream in(records,std::ios::binary); Record r; std::string previous; bool have = false;
            while (fetch(in,r,request.maxLineBytes)) {
                check(progress);
                if (!have || r.text != previous) { store(out,r); previous = r.text; have = true; }
            }
            close(out);
            records = sorted(unique,scratch,LineOrder::Lexical,false,true,request,progress);
        }
        // Column locations follow Scintilla's tab-expanded columns, not UTF-8 byte offsets.
        size_t column = 0;
        ColumnSequence columnSequence;
        if (request.column) {
            const auto &c = request.insertion;
            std::string validated;
            if (c.cancelled || !columnSequence.prepare(c,count,error) ||
                c.text.size() > ResourceLimits::mib(request.resources.selectionTextMiB) ||
                !TextEncoding::encode(c.text,"UTF-8",validated,error)) {
                if (error.empty()) error = "列插入参数无效。";
                return false;
            }
            if (!TextEncoding::scan([&](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); },
                std::max(contentStart(),originalColumn ?
                    (request.caret == UINT64_MAX ? request.end : request.caret) : request.begin),
                range.begin,encoding_,[&](uint32_t cp,uint64_t,uint64_t) {
                    column += cp == '\t' ? request.tabWidth-column%request.tabWidth : 1; return true;
                },[&] { return progress.cancel.load(); },error)) return false;
        }
        uint64_t outputBytes = 0;
        std::vector<DiskChangeHistory::Edit> changes;
        const bool granular = lineCommentCommand(command) || command == CmdTrimTrailing;
        uint64_t inputRaw = range.begin,inputText = 0;
        if (!utf8Position(range.begin,inputText,progress,error)) return false;
        bool changed = false;
        Match columnResult;
        ColumnSelection ordinarySelection{request.begin,request.end};
        const bool ok = rewrite([&](const FileByteSink &sink,std::string &failure) {
            if (!copy(0,range.begin,sink,failure)) return false;
            auto encode = [&](const std::string &text) {
                std::string bytes;
                if (!encodeDiskFragment(text,encoding_,bytes,failure)) return false;
                for (size_t p = 0;!changed && p < bytes.size();) {
                    const auto n = std::min(PageBytes,bytes.size()-p);
                    std::string original;
                    if (range.begin+outputBytes+p > range.end || n > range.end-(range.begin+outputBytes+p) ||
                        !read(range.begin+outputBytes+p,n,original,failure)) changed = true;
                    else changed = original.compare(0,n,bytes,p,n) != 0;
                    p += n;
                }
                if (!sink(bytes.data(),bytes.size())) return false;
                outputBytes += bytes.size(); return true;
            };
            std::ifstream in(records,std::ios::binary); Record r;
            std::string previous; bool havePrevious = false,haveOutput = false;
            std::string previousEol;
            const bool localeSort = command == CmdSortLocaleAsc || command == CmdSortLocaleDesc;
            uint64_t inserted = 0,insertionBytes = 0;
            while (fetch(in,r,request.maxLineBytes)) {
                check(progress);
                const auto originalText = r.text;
                if ((command == CmdRemoveEmptyLines && r.text.empty()) ||
                    (command == CmdRemoveBlankLines && r.text.find_first_not_of(" \t") == std::string::npos)) continue;
                if (command == CmdUniqueAdjacent) {
                    if (havePrevious && previous == r.text) continue;
                    previous = r.text; havePrevious = true;
                }
                if (request.column) {
                    const auto &c = request.insertion;
                    size_t pos = 0,col = 0;
                    while (pos < r.text.size() && col < column) {
                        const auto cp = static_cast<unsigned char>(r.text[pos]);
                        const auto next = col+(cp == '\t' ? request.tabWidth-col%request.tabWidth : 1);
                        if (next > column) break;
                        ++pos;
                        while (pos < r.text.size() && (static_cast<unsigned char>(r.text[pos])&0xc0) == 0x80) ++pos;
                        col = next;
                    }
                    std::string insertion;
                    if (!columnSequence.text(inserted++,insertion,failure)) return false;
                    const size_t padding = originalColumn && pos < r.text.size() ? 0 : column-col;
                    const auto budget = ResourceLimits::mib(request.resources.selectionTextMiB);
                    if (inserted > uint64_t(request.resources.selectionCount) || padding > budget-insertionBytes ||
                        insertion.size() > budget-insertionBytes-padding) {
                        failure = "列插入位置数或文本超过选区资源限额，文档保留。"; return false;
                    }
                    insertion.insert(0,padding,' ');
                    insertionBytes += insertion.size();
                    if (inserted == 1) {
                        std::string before,encoded;
                        if (!encodeDiskFragment(r.text.substr(0,pos),encoding_,before,failure) ||
                            !encodeDiskFragment(insertion,encoding_,encoded,failure)) return false;
                        columnResult = {range.begin+before.size(),range.begin+before.size()+encoded.size()};
                    }
                    r.text.insert(pos,insertion);
                    if (originalColumn) {
                        std::string removed,inserted;
                        if (!encodeDiskFragment(originalText,encoding_,removed,failure) ||
                            !encodeDiskFragment(r.text,encoding_,inserted,failure)) return false;
                        ordinarySelection.replaceLine(range.begin+outputBytes,removed.size(),inserted.size());
                    }
                } else if (lineCommentCommand(command)) r.text = commentTextLine(r.text,command,syntax);
                else transformTextLine(r.text,command,request.tabWidth);
                if (granular) {
                    if (originalText != r.text) {
                        size_t prefix = 0,suffix = 0;
                        while (prefix < originalText.size() && prefix < r.text.size() && originalText[prefix] == r.text[prefix]) ++prefix;
                        while (suffix < originalText.size()-prefix && suffix < r.text.size()-prefix &&
                            originalText[originalText.size()-1-suffix] == r.text[r.text.size()-1-suffix]) ++suffix;
                        std::string leading,removed,inserted;
                        if (!encodeDiskFragment(originalText.substr(0,prefix),encoding_,leading,failure) ||
                            !encodeDiskFragment(originalText.substr(prefix,originalText.size()-prefix-suffix),encoding_,removed,failure) ||
                            !encodeDiskFragment(r.text.substr(prefix,r.text.size()-prefix-suffix),encoding_,inserted,failure)) return false;
                        changes.push_back({inputRaw+leading.size(),removed.size(),inserted.size(),
                            inputText+prefix,originalText.size()-prefix-suffix,r.text.size()-prefix-suffix});
                    }
                    std::string original;
                    if (!encodeDiskFragment(originalText+r.eol,encoding_,original,failure)) return false;
                    inputRaw += original.size(); inputText += originalText.size()+r.eol.size();
                }
                if (r.text.size() > request.maxLineBytes) { failure = "处理后的单行超过内存预算，文档保留。"; return false; }
                const bool preserve = request.column || changeCase || preservesLineEndings(command);
                const bool join = command == CmdEolsToSpaces || command == CmdTrimAndJoin;
                const auto eol = join ? " " : command == CmdEolCRLF ? "\r\n" : command == CmdEolCR ? "\r" :
                    command == CmdEolLF ? "\n" : request.eol;
                if (!preserve && haveOutput && !encode(localeSort ? previousEol : eol)) return false;
                if (!encode(r.text) || (preserve && !encode(r.eol))) return false;
                previousEol = r.eol.empty() ? request.eol : r.eol;
                haveOutput = true;
            }
            if (!request.column && !changeCase && !preservesLineEndings(command) && haveOutput && finalEol) {
                const auto ending = command == CmdEolsToSpaces || command == CmdTrimAndJoin ? " " :
                    command == CmdEolCRLF ? "\r\n" : command == CmdEolCR ? "\r" : command == CmdEolLF ? "\n" : request.eol;
                if (!encode(localeSort ? previousEol : ending)) return false;
            }
            if (!copy(range.end,inputSize,sink,failure)) return false;
            if (granular) std::reverse(changes.begin(),changes.end());
            else if (changed || outputBytes != range.end-range.begin)
                changes.push_back({range.begin,range.end-range.begin,outputBytes});
            return true;
        },progress,error,{},&changes);
        if (ok) outputRange = originalColumn ?
            Match{std::min(ordinarySelection.anchor,ordinarySelection.caret),std::max(ordinarySelection.anchor,ordinarySelection.caret)} :
            request.column ? columnResult : Match{range.begin,range.begin+outputBytes};
        return ok;
    } catch (const std::exception &e) { error = e.what(); return false; }
}

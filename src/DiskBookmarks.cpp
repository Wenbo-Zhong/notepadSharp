#include "DiskBookmarks.h"
#include <stdexcept>

bool diskBookmarkCommand(Command command) {
    switch (command) {
    case CmdToggleBookmark: case CmdNextBookmark: case CmdPrevBookmark: case CmdClearBookmarks:
    case CmdBookmarkCopy: case CmdBookmarkCut: case CmdBookmarkDelete: case CmdBookmarkKeep:
    case CmdBookmarkInvert: case CmdBookmarkPaste: return true;
    default: return false;
    }
}

bool remapDiskBookmarks(const DiskDocument &before,const DiskDocument &after,LineBookmarks &bookmarks,
    DiskDocument::Progress &progress,std::string &error) {
    if (bookmarks.empty()) return true;
    // Transcoding preserves logical lines; byte comparisons only apply to the same encoding.
    if (before.encoding() != after.encoding()) return true;
    uint64_t prefix = 0,suffix = 0;
    const auto common = std::min(before.size(),after.size());
    std::string a,b;
    DiskDocument::Match exact;
    const bool hasExact = after.exactChangeFrom(before,exact);
    if (hasExact && exact.begin <= before.contentStart() && exact.end == before.size() && exact.begin != exact.end) {
        bookmarks.clear(); return true;
    }
    if (hasExact) { prefix = exact.begin; suffix = before.size()-exact.end; }
    while (!hasExact && prefix < common) {
        if (progress.cancel) { error = "书签更新已取消。"; return false; }
        const auto n = static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,common-prefix));
        if (!before.read(prefix,n,a,error) || !after.read(prefix,n,b,error)) return false;
        const auto same = std::mismatch(a.begin(),a.end(),b.begin()).first-a.begin();
        prefix += same; if (static_cast<size_t>(same) != n) break;
    }
    if (!hasExact && prefix == before.size() && prefix == after.size()) return true;
    while (!hasExact && suffix < common-prefix) {
        if (progress.cancel) { error = "书签更新已取消。"; return false; }
        const auto n = static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,common-prefix-suffix));
        if (!before.read(before.size()-suffix-n,n,a,error) || !after.read(after.size()-suffix-n,n,b,error)) return false;
        const auto same = std::mismatch(a.rbegin(),a.rend(),b.rbegin()).first-a.rbegin();
        suffix += same; if (static_cast<size_t>(same) != n) break;
    }
    DiskDocument::Location first,last;
    if (!before.location(prefix,first,progress,error) || !before.location(before.size()-suffix,last,progress,error) ||
        !after.buildLineIndex(progress,error)) return false;
    const auto removed = last.line-first.line;
    const auto added = static_cast<int64_t>(removed)+static_cast<int64_t>(after.lineCount())-static_cast<int64_t>(before.lineCount());
    auto next = bookmarks;
    if (added < 0 || !next.splice(first.line,removed,0) ||
        !next.splice(first.column == 1 ? first.line-1 : first.line,0,static_cast<uint64_t>(added))) {
        error = "无法更新书签行区间。"; return false;
    }
    bookmarks = std::move(next);
    return true;
}

bool editDiskBookmarks(DiskDocument &document,Command command,LineBookmarks &bookmarks,
    const std::string &paste,std::string &copied,DiskDocument::Progress &progress,std::string &error,
    const ResourceLimits &limits) {
    error.clear(); copied.clear();
    const bool copy = command == CmdBookmarkCopy;
    if ((!copy && command != CmdBookmarkDelete && command != CmdBookmarkKeep && command != CmdBookmarkPaste) || document.binary()) {
        error = "书签文本操作无效。"; return false;
    }
    if (bookmarks.empty()) { error = "文档中没有书签行。"; return false; }
    std::string replacement;
    const auto budget = ResourceLimits::mib(limits.selectionTextMiB);
    if (command == CmdBookmarkPaste) {
        if (paste.empty()) return true;
        if (paste.size() > budget || paste.find_first_of("\r\n\0",0,3) != std::string::npos ||
            !encodeDiskFragment(paste,document.encoding(),replacement,error)) {
            if (error.empty()) error = "粘贴到书签行需要不超过选区文本资源限额的单行文字。";
            return false;
        }
    }
    LineBookmarks next(bookmarks.rangeLimit());
    const auto size = document.size();
    auto write = [&](const FileByteSink &sink,std::string &failure) {
        uint64_t pendingBegin = 0,pendingEnd = 0;
        auto flush = [&] {
            while (pendingBegin < pendingEnd) {
                if (progress.cancel) { failure = "书签操作已取消。"; return false; }
                std::string bytes;
                if (!document.read(pendingBegin,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,pendingEnd-pendingBegin)),bytes,failure) ||
                    !sink(bytes.data(),bytes.size())) return false;
                pendingBegin += bytes.size();
            }
            return true;
        };
        auto span = [&](uint64_t begin,uint64_t end) {
            if (pendingEnd != begin && !flush()) return false;
            if (pendingBegin == pendingEnd) pendingBegin = begin;
            pendingEnd = end; return true;
        };
        if (!copy && !span(0,document.contentStart())) return false;
        uint64_t line = 1,outputLine = 1,begin = document.contentStart(),bodyEnd = begin,inserted = 0;
        bool cr = false,ok = true;
        auto emit = [&](uint64_t end) {
            const bool marked = bookmarks.contains(line);
            if (copy) { if (marked) ok = span(begin,end); }
            else if (command == CmdBookmarkPaste) {
                if (marked) {
                    // Bound the entire expansion, even with millions of marked lines.
                    if (replacement.size() > budget-inserted) { failure = "书签粘贴合计超过选区文本资源限额，文档保留。"; return false; }
                    inserted += replacement.size();
                    ok = flush() && sink(replacement.data(),replacement.size()) && span(bodyEnd,end);
                } else ok = span(begin,end);
                if (marked && !next.add(outputLine,outputLine)) { failure = "书签区间超过上限。"; return false; }
                ++outputLine;
            } else if (command == CmdBookmarkKeep ? marked : !marked) {
                ok = span(begin,end);
                if (marked && !next.add(outputLine,outputLine)) { failure = "书签区间超过上限。"; return false; }
                ++outputLine;
            }
            ++line; begin = bodyEnd = end; cr = false; return ok;
        };
        const bool scanned = TextEncoding::scan([&](uint64_t p,size_t n,std::string &b,std::string &e) { return document.read(p,n,b,e); },
            size,document.contentStart(),document.encoding(),[&](uint32_t cp,uint64_t p,uint64_t end) {
                progress.bytes = end;
                if (cr) {
                    if (cp == '\n') return ok = emit(end);
                    if (!emit(p)) { ok = false; return false; }
                }
                if (cp == '\r') { bodyEnd = p; cr = true; }
                else if (cp == '\n') { bodyEnd = p; return ok = emit(end); }
                else bodyEnd = end;
                return true;
            },[&] { return progress.cancel.load(); },failure);
        if (!scanned || !ok) return false;
        if (cr && !emit(size)) return false;
        return emit(size) && flush();
    };
    if (!copy) {
        if (!document.rewrite(write,progress,error)) return false;
        bookmarks = std::move(next); return true;
    }
    std::string bytes,text;
    if (!write([&](const char *data,size_t n) {
        if (n > budget-bytes.size()) { error = "书签文本超过选区文本资源限额。"; return false; }
        bytes.append(data,n); return true;
    },error)) return false;
    size_t consumed = 0;
    if (!TextEncoding::decodeAvailable(bytes,document.encoding(),text,consumed,error) || consumed != bytes.size()) return false;
    if (text.size() > budget || text.find('\0') != std::string::npos) {
        error = "书签文本包含 NUL 或超过选区文本资源限额。"; return false;
    }
    copied = std::move(text); return true;
}

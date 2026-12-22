#include "DiskSelections.h"
#include "Scintilla.h"
#include "App.h"
#include "DiskTransforms.h"
#include <numeric>
#include <set>

namespace {
bool trimSelection(DiskSelection &previous,const DiskSelection &range) {
    const auto a = std::pair<uint64_t,uint64_t>{previous.anchor,previous.anchorSpace};
    const auto c = std::pair<uint64_t,uint64_t>{previous.caret,previous.caretSpace};
    const auto ra = std::pair<uint64_t,uint64_t>{range.anchor,range.anchorSpace};
    const auto rc = std::pair<uint64_t,uint64_t>{range.caret,range.caretSpace};
    auto begin = std::min(a,c),end = std::max(a,c);
    const auto start = std::min(ra,rc),stop = std::max(ra,rc);
    if (start <= end && stop >= begin) {
        if ((begin > start && end < stop) || (begin < start && end > stop)) end = begin;
        else if (begin <= start) end = start;
        else begin = stop;
        const auto anchor = a > c ? end : begin,caret = a > c ? begin : end;
        previous = {anchor.first,caret.first,anchor.second,caret.second};
        return begin == end;
    }
    return false;
}
bool valid(const DiskDocument &document,const DiskSelections &selection,const ResourceLimits &limits,std::string &error) {
    if (selection.empty() || selection.main >= selection.ranges.size() ||
        selection.ranges.size() > static_cast<size_t>(limits.selectionCount)) {
        error = "全文选区数量无效或超过资源限额。"; return false;
    }
    for (const auto &range : selection.ranges)
        if (range.begin() < document.contentStart() || range.end() > document.size()) {
            error = "全文选区超出文档。"; return false;
        }
    if (selection.mode < 0 || selection.mode > SC_SEL_THIN ||
        (selection.rectangular() && (selection.rectangle.begin() < document.contentStart() ||
            selection.rectangle.end() > document.size()))) { error = "全文选区模式或矩形端点无效。"; return false; }
    for (const auto &r : selection.ranges)
        if (r.anchorSpace > INT32_MAX || r.caretSpace > INT32_MAX) { error = "全文选区虚拟空间无效。"; return false; }
    return true;
}
bool copy(const DiskDocument &document,uint64_t begin,uint64_t end,const FileByteSink &sink,
    DiskDocument::Progress &progress,std::string &error) {
    while (begin < end) {
        if (progress.cancel) { error = "全文多选编辑已取消。"; return false; }
        std::string part;
        if (!document.read(begin,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,end-begin)),part,error) ||
            !sink(part.data(),part.size())) return false;
        begin += part.size(); progress.bytes = begin;
    }
    return true;
}
}
DiskSelections addDiskSelection(DiskSelections selection,const DiskSelection &range,bool trimMain) {
    std::vector<DiskSelection> next;
    for (size_t i = 0;i < selection.ranges.size();++i) {
        auto previous = selection.ranges[i];
        if ((trimMain || i != selection.main) && trimSelection(previous,range)) continue;
        next.push_back(previous);
    }
    next.push_back(range); selection.ranges = std::move(next); selection.main = selection.ranges.size()-1;
    return selection;
}
DiskSelections replaceDiskMainSelection(DiskSelections selection,const DiskSelection &range,bool trimOthers) {
    std::vector<DiskSelection> next;
    size_t main = 0;
    for (size_t n = 0;n < selection.ranges.size();++n) {
        auto r = selection.ranges[n];
        if (n == selection.main) { main = next.size(); next.push_back(range); }
        else if (!trimOthers || !trimSelection(r,range)) next.push_back(r);
    }
    selection.ranges = std::move(next); selection.main = main; return selection;
}
void removeDuplicateDiskCarets(DiskSelections &selection) {
    std::set<std::pair<uint64_t,uint64_t>> seen;
    std::vector<DiskSelection> next;
    size_t removed = 0;
    for (size_t i = 0;i < selection.ranges.size();++i) {
        const auto &range = selection.ranges[i];
        if (range.empty() && !seen.insert({range.caret,range.caretSpace}).second) {
            if (i <= selection.main) ++removed;
        } else next.push_back(range);
    }
    selection.main -= std::min(removed,selection.main);
    selection.ranges = std::move(next);
}
bool selectDiskOccurrences(const DiskDocument &document,const DiskSelections &selection,bool each,
    DiskSelections &result,const ResourceLimits &limits,DiskDocument::Progress &progress,std::string &error,int flags) {
    error.clear();
    if (!valid(document,selection,limits,error)) return false;
    if (progress.cancel) { error = "全文多选已取消。"; return false; }
    auto next = selection;
    const auto main = next.ranges[next.main];
    const bool allEmpty = std::all_of(next.ranges.begin(),next.ranges.end(),[](const auto &r) { return r.begin() == r.end(); });
    if (allEmpty) {
        DiskDocument::Match word;
        if (!diskWordSelection(document,main.caret,word,progress,error)) return false;
        next.ranges = {{word.begin,word.end}}; next.main = 0; result = std::move(next); return true;
    }
    const auto budget = ResourceLimits::mib(limits.selectionTextMiB);
    if (main.end()-main.begin() > budget) { error = "用于多选的文本超过资源限额。"; return false; }
    std::string raw,text;
    if (!copy(document,main.begin(),main.end(),[&](const char *p,size_t n) { raw.append(p,n); return true; },progress,error)) return false;
    size_t consumed = 0;
    if (!TextEncoding::decodeAvailable(raw,document.encoding(),text,consumed,error) || consumed != raw.size()) return false;
    if (text.size() > budget) { error = "用于多选的显示文本超过资源限额。"; return false; }
    // A nonempty auxiliary selection with an empty main has no literal pattern.
    if (text.empty()) { result = std::move(next); return true; }
    FindRequest query; query.find = text;
    query.matchCase = (flags&SCFIND_MATCHCASE) != 0; query.wholeWord = (flags&SCFIND_WHOLEWORD) != 0;
    // New literal matches never overlap each other. Index only the incoming selections
    // while appending matches separately; selecting 'each' remains O(n log n).
    const size_t incoming = next.ranges.size();
    std::vector<bool> alive(incoming,true);
    std::vector<DiskSelection> addedRanges;
    std::multimap<uint64_t,size_t> intervals;
    for (size_t i = 0;i < incoming;++i) intervals.emplace(next.ranges[i].begin(),i);
    uint64_t previousEnd = 0; bool disjoint = true;
    for (const auto &[begin,i] : intervals) {
        if (begin < previousEnd) disjoint = false;
        previousEnd = std::max(previousEnd,next.ranges[i].end());
    }
    size_t retained = incoming;
    auto publish = [&] {
        std::vector<DiskSelection> ranges; ranges.reserve(retained+addedRanges.size());
        for (size_t i = 0;i < incoming;++i) if (alive[i]) ranges.push_back(next.ranges[i]);
        ranges.insert(ranges.end(),addedRanges.begin(),addedRanges.end());
        if (!addedRanges.empty()) next.main = ranges.size()-1;
        next.ranges = std::move(ranges); result = std::move(next);
    };
    for (const auto bounds : {DiskDocument::Match{main.end(),document.size()},
                             DiskDocument::Match{document.contentStart(),main.begin()}}) {
        if (bounds.begin == bounds.end) continue;
        bool added = false,rejected = false;
        if (!document.scanSearch(query,false,[&](const DiskDocument::Match &match,const std::string &) {
            if (match.end > bounds.end) return false;
            // Scintilla trims prior auxiliary selections, then appends the new main.
            auto at = intervals.lower_bound(match.begin);
            if (disjoint) {
                while (at != intervals.begin()) {
                    const auto before = std::prev(at);
                    if (next.ranges[before->second].end() < match.begin) break;
                    at = before;
                }
            } else at = intervals.begin();
            std::vector<std::pair<uint64_t,size_t>> shifted;
            while (at != intervals.end() && at->first <= match.end) {
                const auto i = at->second;
                auto &r = next.ranges[i];
                auto begin = r.begin(),end = r.end();
                if (match.begin <= end && match.end >= begin && i != next.main) {
                    if ((begin > match.begin && end < match.end) || (begin < match.begin && end > match.end)) end = begin;
                    else if (begin <= match.begin) end = match.begin;
                    else begin = match.end;
                    r = r.anchor > r.caret ? DiskSelection{end,begin} : DiskSelection{begin,end};
                    if (begin == end) {
                        alive[i] = false; --retained; at = intervals.erase(at);
                        continue;
                    }
                    if (begin != at->first) {
                        shifted.emplace_back(begin,i); at = intervals.erase(at); continue;
                    }
                }
                ++at;
            }
            for (const auto &entry : shifted) intervals.emplace(entry);
            if (retained+addedRanges.size() >= static_cast<size_t>(limits.selectionCount)) { rejected = true; return false; }
            addedRanges.push_back({match.begin,match.end});
            added = true; return each;
        },progress,error,1024*1024,bounds.begin)) return false;
        if (rejected) { error = "全文多选达到选区数量资源限额，原选区保留。"; return false; }
        if (!each && added) { publish(); return true; }
    }
    if (progress.cancel) { error = "全文多选已取消，原选区保留。"; return false; }
    publish(); return true;
}
DiskSelections dropDiskSelection(DiskSelections selection,size_t index) {
    if (selection.ranges.size() <= 1 || index >= selection.ranges.size()) return selection;
    selection.ranges.erase(selection.ranges.begin()+index);
    if (selection.main >= index)
        selection.main = selection.main ? selection.main-1 : selection.ranges.size()-1;
    return selection;
}
bool editDiskSelections(DiskDocument &document,const DiskSelections &selection,const DiskNavigationRequest &request,
    DiskSelections &result,const ResourceLimits &limits,DiskDocument::Progress &progress,std::string &error,
    std::vector<DiskEditSpan> *spans) {
    error.clear();
    if (spans) spans->clear();
    if (!valid(document,selection,limits,error)) return false;
    struct Edit { DiskDocument::Match range; std::string bytes; size_t index; };
    std::vector<Edit> edits;
    auto next = selection;
    uint64_t total = 0;
    const bool text = diskTextEditMessage(request.message);
    const bool mainOnly = request.message == SCI_DOCUMENTSTART || request.message == SCI_DOCUMENTSTARTEXTEND ||
        request.message == SCI_DOCUMENTEND || request.message == SCI_DOCUMENTENDEXTEND ||
        request.message == SCI_PARAUP || request.message == SCI_PARAUPEXTEND ||
        request.message == SCI_PARADOWN || request.message == SCI_PARADOWNEXTEND ||
        request.message == SCI_GOTOPOS || request.message == SCI_GOTOLINE || request.message == SCI_CLEARALL;
    const bool mainExtend = request.message == SCI_DOCUMENTSTARTEXTEND || request.message == SCI_DOCUMENTENDEXTEND ||
        request.message == SCI_PARAUPEXTEND || request.message == SCI_PARADOWNEXTEND ||
        (selection.moveExtends && (request.message == SCI_DOCUMENTSTART || request.message == SCI_DOCUMENTEND ||
            request.message == SCI_PARAUP || request.message == SCI_PARADOWN));
    for (size_t i = 0;i < selection.ranges.size();++i) {
        if (mainOnly && i != selection.main) continue;
        if (progress.cancel) { error = "全文多选编辑已取消，文档保留。"; return false; }
        auto local = request;
        local.moveExtends = selection.moveExtends;
        local.anchor = selection.ranges[i].anchor; local.caret = selection.ranges[i].caret;
        DiskNavigationResult plan; std::string bytes;
        if (text) {
            if (request.message == SCI_REPLACESEL && !request.multipleTyping && i != selection.main)
                local.text.clear();
            if (!planDiskTextEdit(document,local,plan,bytes,progress,error)) return false;
        } else {
            if (!planDiskNavigation(document,local,plan,progress,error)) return false;
            if (plan.clipboard) { error = "请使用全文多选复制或剪切。"; return false; }
        }
        next.ranges[i] = {plan.anchor,plan.caret};
        if (plan.erase.begin != plan.erase.end || !bytes.empty()) {
            if (bytes.size() > ResourceLimits::mib(limits.selectionTextMiB)-total) {
                error = "全文多选编辑输出超过资源限额，文档保留。"; return false;
            }
            total += bytes.size(); edits.push_back({plan.erase,std::move(bytes),i});
        }
    }
    if (edits.empty()) {
        if ((request.message == SCI_REPLACESEL && !request.multipleTyping) || (mainOnly && !mainExtend)) {
            next.ranges = {next.ranges[next.main]}; next.main = 0;
        }
        removeDuplicateDiskCarets(next);
        result = std::move(next); return true;
    }
    std::sort(edits.begin(),edits.end(),[](const auto &a,const auto &b) { return a.range.begin < b.range.begin; });
    // Deletion plans may meet or overlap after moving adjacent carets.
    std::vector<Edit> combined;
    for (const auto &edit : edits) {
        if (!combined.empty() && combined.back().range.end >= edit.range.begin) {
            auto &previous = combined.back();
            if (previous.bytes.empty() && edit.bytes.empty()) previous.range.end = std::max(previous.range.end,edit.range.end);
            else if (previous.range.end > edit.range.begin || previous.range.begin == edit.range.begin) {
                error = "全文多选编辑范围重叠，文档保留。"; return false;
            } else combined.push_back(edit);
        } else combined.push_back(edit);
    }
    std::vector<uint64_t> outputBegin; outputBegin.reserve(combined.size());
    uint64_t from = 0,out = 0;
    for (const auto &edit : combined) {
        out += edit.range.begin-from; outputBegin.push_back(out);
        out += edit.bytes.size(); from = edit.range.end;
    }
    auto map = [&](uint64_t position) {
        const auto at = std::lower_bound(combined.begin(),combined.end(),position,
            [](const Edit &edit,uint64_t p) { return edit.range.end < p; });
        if (at == combined.end()) return out+position-from;
        const auto index = static_cast<size_t>(at-combined.begin());
        return position < at->range.begin ? outputBegin[index]-(at->range.begin-position) :
            outputBegin[index]+at->bytes.size();
    };
    std::vector<const Edit *> owning(selection.ranges.size(),nullptr);
    for (const auto &edit : edits) owning[edit.index] = &edit;
    // Map original endpoints through all edits, using the owning plan only for its local movement.
    for (size_t i = 0;i < next.ranges.size();++i) {
        auto &r = next.ranges[i];
        const auto *own = owning[i];
        // Plans express positions after their own edit. Later edits must compare against the
        // original selected position rather than the new encoded length.
        const auto delta = !own ? int64_t(0) :
            static_cast<int64_t>(own->bytes.size())-static_cast<int64_t>(own->range.end-own->range.begin);
        auto endpoint = [&](uint64_t p) {
            const auto original = own && p >= own->range.begin+own->bytes.size() ?
                static_cast<uint64_t>(static_cast<int64_t>(p)-delta) : p;
            return map(original);
        };
        r = {endpoint(r.anchor),endpoint(r.caret)};
    }
    if ((request.message == SCI_REPLACESEL && !request.multipleTyping) || (mainOnly && !mainExtend)) {
        next.ranges = {next.ranges[next.main]}; next.main = 0;
    }
    removeDuplicateDiskCarets(next);
    if (!document.rewrite([&](const FileByteSink &sink,std::string &failure) {
            uint64_t from = 0;
            for (const auto &edit : combined) {
                if (!copy(document,from,edit.range.begin,sink,progress,failure)) return false;
                for (size_t p = 0;p < edit.bytes.size();) {
                    if (progress.cancel) { failure = "全文多选编辑已取消。"; return false; }
                    const auto n = std::min(DiskDocument::PageBytes,edit.bytes.size()-p);
                    if (!sink(edit.bytes.data()+p,n)) return false;
                    p += n;
                }
                from = edit.range.end;
            }
            return copy(document,from,document.size(),sink,progress,failure);
        },progress,error)) return false;
    if (spans) for (const auto &edit : combined) spans->push_back({edit.range,edit.bytes.size()});
    result = std::move(next); return true;
}
bool readDiskSelectionText(const DiskDocument &document,const DiskSelection &selection,uint64_t maximum,
    std::string &text,DiskDocument::Progress &progress,std::string &error) {
    if (!selection.anchorByte && !selection.caretByte)
        return document.readText(selection.begin(),selection.end(),maximum,text,progress,error);
    uint64_t anchor = 0,caret = 0,length = 0,rawBegin = 0,rawEnd = 0,origin = 0;
    if (!document.utf8Position(selection.anchor,anchor,progress,error) ||
        !document.utf8Position(selection.caret,caret,progress,error) ||
        !document.utf8Position(document.size(),length,progress,error)) return false;
    anchor += selection.anchorByte; caret += selection.caretByte;
    const auto begin = std::min(anchor,caret),end = std::max(anchor,caret);
    if (end > length || end-begin > maximum) { error = "选区字节超出文档或资源限额。"; return false; }
    if (!document.sourcePosition(begin,rawBegin,progress,error) ||
        !document.sourcePosition(end+std::min<uint64_t>(4,length-end),rawEnd,progress,error) ||
        !document.utf8Position(rawBegin,origin,progress,error)) return false;
    std::string decoded;
    if (!document.readText(rawBegin,rawEnd,maximum+8,decoded,progress,error)) return false;
    if (begin < origin || end-origin > decoded.size()) { error = "无法恢复选区的 UTF-8 字节边界。"; return false; }
    text = decoded.substr(begin-origin,end-begin); return true;
}

bool prepareDiskClipboard(const DiskDocument &document,const DiskSelections &selection,
    const DiskNavigationRequest &request,DiskClipboardPlan &result,const ResourceLimits &limits,
    DiskDocument::Progress &progress,std::string &error) {
    error.clear();
    if (!valid(document,selection,limits,error)) return false;
    if (progress.cancel) { error = "复制/剪切已取消，文档和剪贴板保留。"; return false; }
    const auto message = request.message;
    // Native LineCut's SetSelection regenerates an existing rectangle from its
    // descriptor, so it cuts that rectangle instead of expanding the main row.
    const bool line = message == SCI_LINECOPY || (message == SCI_LINECUT && !selection.rectangular());
    const bool allow = message == SCI_COPYALLOWLINE || message == SCI_CUTALLOWLINE;
    const bool cut = message == SCI_CUT || message == SCI_LINECUT || message == SCI_CUTALLOWLINE;
    const bool byteEndpoints = std::any_of(selection.ranges.begin(),selection.ranges.end(),
        [](const auto &r) { return r.anchorByte || r.caretByte; });
    if (byteEndpoints && !line && !cut) {
        DiskClipboardPlan next; next.selection = selection;
        const auto budget = ResourceLimits::mib(limits.selectionTextMiB);
        for (const auto &r : selection.ranges) {
            std::string text;
            if (!readDiskSelectionText(document,r,budget-next.text.size(),text,progress,error)) return false;
            if (text.find('\0') != std::string::npos) { error = "复制包含 NUL，剪贴板保留。"; return false; }
            next.text += text;
        }
        next.publish = !next.text.empty();
        result = std::move(next); return true;
    }
    if (!line && !allow && message != SCI_COPY && message != SCI_CUT && message != SCI_LINECUT) {
        error = "不支持的全文剪贴板命令。"; return false;
    }
    const bool allEmpty = std::all_of(selection.ranges.begin(),selection.ranges.end(),
        [](const auto &r) { return r.empty(); });
    DiskClipboardPlan next; next.selection = selection;
    next.rectangular = selection.rectangular();
    std::vector<DiskDocument::Match> ranges,deletes;
    std::string suffix;
    if (line || (allow && allEmpty)) {
        auto local = request;
        const auto &main = selection.ranges[selection.main];
        local.anchor = main.anchor; local.caret = main.caret;
        DiskNavigationResult plan;
        if (!planDiskNavigation(document,local,plan,progress,error)) return false;
        suffix = plan.clipboardSuffix; next.publish = true;
        if (message == SCI_LINECUT) {
            next.selection.ranges[next.selection.main] = {plan.clipboardRange.end,plan.clipboardRange.begin};
            next.publish = std::any_of(next.selection.ranges.begin(),next.selection.ranges.end(),
                [](const auto &range) { return range.begin() != range.end(); });
            for (const auto &range : next.selection.ranges) ranges.push_back({range.begin(),range.end()});
            if (!request.multipleTyping && !selection.rectangular()) {
                next.selection.ranges = {next.selection.ranges[next.selection.main]}; next.selection.main = 0;
            }
            for (const auto &range : next.selection.ranges)
                if (range.begin() != range.end()) deletes.push_back({range.begin(),range.end()});
        } else {
            ranges.push_back(plan.clipboardRange);
            next.rectangular = false;
            if (cut) deletes.push_back(plan.erase);
        }
    } else {
        next.publish = !allEmpty;
        for (const auto &r : selection.ranges) ranges.push_back({r.begin(),r.end()});
        if (cut) {
            if (!request.multipleTyping && !selection.rectangular()) {
                next.selection.ranges = {selection.ranges[selection.main]}; next.selection.main = 0;
            }
            for (const auto &r : next.selection.ranges)
                if (r.begin() != r.end()) deletes.push_back({r.begin(),r.end()});
        }
    }
    const auto budget = ResourceLimits::mib(limits.selectionTextMiB);
    const bool rectangleRows = selection.mode == SC_SEL_RECTANGLE &&
        (message == SCI_COPY || message == SCI_CUT || message == SCI_LINECUT || (allow && !allEmpty));
    if (rectangleRows)
        std::sort(ranges.begin(),ranges.end(),[](const auto &a,const auto &b) {
            return a.begin == b.begin ? a.end < b.end : a.begin < b.begin;
        });
    uint64_t total = 0;
    for (const auto &range : ranges) {
        if (range.end-range.begin > budget-total) { error = "全文复制超过选区文本资源限额。"; return false; }
        total += range.end-range.begin;
        std::string raw,decoded; size_t consumed = 0;
        if (!copy(document,range.begin,range.end,[&](const char *p,size_t n) { raw.append(p,n); return true; },progress,error) ||
            !TextEncoding::decodeAvailable(raw,document.encoding(),decoded,consumed,error)) return false;
        if (consumed != raw.size()) { error = "选区边界截断了编码字符。"; return false; }
        if (decoded.size() > budget-next.text.size() || decoded.find('\0') != std::string::npos) {
            error = "复制包含 NUL 或显示文本超过选区文本资源限额。"; return false;
        }
        next.text += decoded;
        if (rectangleRows) {
            if (request.eol.size() > budget-next.text.size()) { error = "矩形复制超过选区文本资源限额。"; return false; }
            next.text += request.eol;
        }
    }
    if (suffix.size() > budget-next.text.size()) { error = "复制超过选区文本资源限额。"; return false; }
    next.text += suffix;
    std::sort(deletes.begin(),deletes.end(),[](const auto &a,const auto &b) { return a.begin < b.begin; });
    std::vector<DiskDocument::Match> merged;
    for (const auto &range : deletes) {
        if (range.begin == range.end) continue;
        if (!merged.empty() && range.begin <= merged.back().end) merged.back().end = std::max(merged.back().end,range.end);
        else merged.push_back(range);
    }
    std::vector<uint64_t> starts;
    uint64_t removed = 0;
    for (const auto &range : merged) { starts.push_back(range.begin-removed); removed += range.end-range.begin; }
    auto map = [&](uint64_t p) {
        const auto at = std::lower_bound(merged.begin(),merged.end(),p,
            [](const auto &range,uint64_t p) { return range.end < p; });
        if (at == merged.end()) return p-removed;
        const auto index = static_cast<size_t>(at-merged.begin());
        return p < at->begin ? starts[index]-(at->begin-p) : starts[index];
    };
    if (cut) {
        for (auto &range : next.selection.ranges) {
            if (range.anchor == range.caret) {
                range.anchorSpace = range.caretSpace = std::min(range.anchorSpace,range.caretSpace);
                range.anchor = range.caret = map(range.caret);
            } else range = {map(range.anchor),map(range.caret)};
        }
        if (selection.rectangular()) {
            next.selection.mode = SC_SEL_THIN;
            const auto &first = next.selection.ranges.front(),&last = next.selection.ranges.back();
            next.selection.rectangle = {first.caret,last.anchor,first.caretSpace,last.anchorSpace};
        }
        if (!(message == SCI_CUTALLOWLINE && allEmpty)) removeDuplicateDiskCarets(next.selection);
    }
    if (!merged.empty()) {
        for (const auto &range : merged) next.edits.push_back({range,0});
        auto output = document.snapshot(error);
        if (!output) return false;
        struct Cleanup { DiskDocument *document; ~Cleanup() { document->discard(); } } cleanup{output.get()};
        if (!output->rewrite([&](const FileByteSink &sink,std::string &failure) {
                uint64_t from = 0;
                for (const auto &range : merged) {
                    if (!copy(document,from,range.begin,sink,progress,failure)) return false;
                    from = range.end;
                }
                return copy(document,from,document.size(),sink,progress,failure);
            },progress,error)) return false;
        next.adoption = document.prepareAdoption(*output,progress,error);
        if (!next.adoption) return false;
    }
    if (progress.cancel) { error = "复制/剪切已取消，文档和剪贴板保留。"; return false; }
    result = std::move(next); return true;
}
bool transformDiskSelections(DiskDocument &document,const DiskSelections &selection,const DiskTransformRequest &request,
    DiskSelections &result,DiskDocument::Progress &progress,std::string &error) {
    error.clear();
    if (!valid(document,selection,request.resources,error)) return false;
    if (request.command != CmdTrimTrailing && request.command != CmdEolCRLF &&
        request.command != CmdEolLF && request.command != CmdEolCR) {
        error = "该转换没有全文选区映射。"; return false;
    }
    auto next = selection;
    struct Endpoint { uint64_t source,value; size_t index; bool anchor,moveEqual,ready = false; uint64_t space = 0; };
    std::vector<Endpoint> endpoints; endpoints.reserve(selection.ranges.size()*2);
    for (size_t i = 0;i < selection.ranges.size();++i) {
        const auto &range = selection.ranges[i];
        endpoints.push_back({range.anchor,0,i,true,range.anchor < range.caret,false,range.anchorSpace});
        endpoints.push_back({range.caret,0,i,false,range.caret < range.anchor,false,range.caretSpace});
    }
    std::sort(endpoints.begin(),endpoints.end(),[](const auto &a,const auto &b) { return a.source < b.source; });
    size_t endpoint = 0;
    int64_t delta = 0;
    struct Change { bool insertion; uint64_t position,length; };
    auto changes = [&](uint64_t begin,uint64_t end,std::initializer_list<Change> operations) {
        while (endpoint < endpoints.size() && endpoints[endpoint].source < begin) {
            auto &point = endpoints[endpoint++];
            if (!point.ready) point.value = static_cast<uint64_t>(static_cast<int64_t>(point.source)+delta);
            point.ready = true;
        }
        const auto outputBegin = static_cast<uint64_t>(static_cast<int64_t>(begin)+delta);
        for (size_t i = endpoint;i < endpoints.size() && endpoints[i].source <= end;++i) {
            auto &point = endpoints[i];
            if (!point.ready) point.value = static_cast<uint64_t>(static_cast<int64_t>(point.source)+delta);
            point.ready = true;
            for (const auto &change : operations) {
                const auto position = outputBegin+change.position;
                if (change.insertion) {
                    if (point.value == position && point.space) {
                        --point.space; point.value += change.length;
                    } else if (point.value > position || (point.value == position && point.moveEqual)) point.value += change.length;
                } else {
                    if (point.value >= position && point.value <= position+change.length) point.space = 0;
                    if (point.value > position)
                        point.value = point.value >= position+change.length ? point.value-change.length : position;
                }
            }
        }
        // A boundary endpoint may also be affected by the next adjacent terminator.
        while (endpoint < endpoints.size() && endpoints[endpoint].source < end) ++endpoint;
        for (const auto &change : operations)
            delta += change.insertion ? static_cast<int64_t>(change.length) : -static_cast<int64_t>(change.length);
    };
    auto output = document.snapshot(error);
    if (!output) return false;
    struct Cleanup { DiskDocument *document; ~Cleanup() { document->discard(); } } cleanup{output.get()};
    if (document.binary()) { error = "全文转换需要文本编码。"; return false; }
    const bool trim = request.command == CmdTrimTrailing;
    std::string eol,encodedCR,encodedLF;
    if (!trim && !encodeDiskFragment(request.command == CmdEolCRLF ? "\r\n" : request.command == CmdEolCR ? "\r" : "\n",
            document.encoding(),eol,error)) return false;
    if (!trim && (!encodeDiskFragment("\r",document.encoding(),encodedCR,error) ||
        !encodeDiskFragment("\n",document.encoding(),encodedLF,error))) return false;
    if (!output->rewrite([&](const FileByteSink &sink,std::string &failure) {
            auto copy = [&](uint64_t begin,uint64_t end) {
                while (begin < end) {
                    if (progress.cancel) { failure = "全文转换已取消，文档保留。"; return false; }
                    std::string part;
                    if (!document.read(begin,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,end-begin)),part,failure) ||
                        !sink(part.data(),part.size())) return false;
                    begin += part.size(); progress.bytes = begin;
                }
                return true;
            };
            if (!copy(0,document.contentStart())) return false;
            uint64_t run = document.contentStart(),whitespace = UINT64_MAX,crBegin = 0,crEnd = 0;
            bool pendingCR = false,ok = true;
            auto terminator = [&](uint64_t begin,uint64_t end,bool cr = false) {
                if (trim) {
                    if (whitespace != UINT64_MAX) changes(whitespace,begin,{{false,0,begin-whitespace}});
                } else {
                    const bool pair = end-begin == encodedCR.size()+encodedLF.size();
                    if (pair) {
                        if (request.command == CmdEolCR) changes(begin,end,{{false,encodedCR.size(),encodedLF.size()}});
                        else if (request.command == CmdEolLF) changes(begin,end,{{false,0,encodedCR.size()}});
                    } else if (cr) {
                        if (request.command == CmdEolCRLF) changes(begin,end,{{true,encodedCR.size(),encodedLF.size()}});
                        else if (request.command == CmdEolLF)
                            changes(begin,end,{{true,0,encodedLF.size()},{false,encodedLF.size(),encodedCR.size()}});
                    } else {
                        if (request.command == CmdEolCRLF) changes(begin,end,{{true,0,encodedCR.size()}});
                        else if (request.command == CmdEolCR)
                            changes(begin,end,{{true,0,encodedCR.size()},{false,encodedCR.size(),encodedLF.size()}});
                    }
                }
                if (!copy(run,trim && whitespace != UINT64_MAX ? whitespace : begin) ||
                    !(trim ? copy(begin,end) : sink(eol.data(),eol.size()))) return false;
                run = end; whitespace = UINT64_MAX; return true;
            };
            if (!TextEncoding::scan([&](uint64_t p,size_t n,std::string &bytes,std::string &error) {
                    return document.read(p,n,bytes,error);
                },document.size(),document.contentStart(),document.encoding(),[&](uint32_t cp,uint64_t begin,uint64_t end) {
                    if (!trim && pendingCR) {
                        pendingCR = false;
                        if (cp == '\n') { ok = terminator(crBegin,end,true); return ok; }
                        if (!(ok = terminator(crBegin,crEnd,true))) return false;
                    }
                    if (!trim && cp == '\r') { crBegin = begin; crEnd = end; pendingCR = true; }
                    else if (cp == '\r' || cp == '\n') ok = terminator(begin,end);
                    else if (trim && (cp == ' ' || cp == '\t')) { if (whitespace == UINT64_MAX) whitespace = begin; }
                    else whitespace = UINT64_MAX;
                    return ok;
                },[&] { return progress.cancel.load(); },failure) || !ok) return false;
            if (pendingCR && !terminator(crBegin,crEnd,true)) return false;
            if (trim && whitespace != UINT64_MAX)
                changes(whitespace,document.size(),{{false,0,document.size()-whitespace}});
            return copy(run,trim && whitespace != UINT64_MAX ? whitespace : document.size());
        },progress,error)) return false;
    // Avoid publishing a recovery/undo entry for an unchanged whole-document command.
    bool same = output->size() == document.size();
    for (uint64_t p = 0;same && p < document.size();) {
        if (progress.cancel) { error = "全文转换已取消，文档保留。"; return false; }
        std::string before,after;
        const auto count = static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,document.size()-p));
        if (!document.read(p,count,before,error) || !output->read(p,count,after,error)) return false;
        same = before == after; p += count;
    }
    if (same) { result = selection; return true; }
    for (auto &point : endpoints) {
        if (!point.ready) point.value = static_cast<uint64_t>(static_cast<int64_t>(point.source)+delta);
        auto &range = next.ranges[point.index];
        (point.anchor ? range.anchor : range.caret) = point.value;
        (point.anchor ? range.anchorSpace : range.caretSpace) = point.space;
    }
    if (next.rectangular()) {
        const auto &first = next.ranges.front(),&last = next.ranges.back();
        next.rectangle = {first.anchor,last.caret,first.anchorSpace,last.caretSpace};
    }
    auto prepared = document.prepareAdoption(*output,progress,error);
    if (!prepared) return false;
    if (progress.cancel) { error = "全文转换已取消，文档保留。"; return false; }
    if (!document.adopt(*prepared,error)) return false;
    result = std::move(next); return true;
}

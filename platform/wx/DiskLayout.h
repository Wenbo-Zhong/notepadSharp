#pragma once
#include "DiskSyntax.h"
#include "DiskOverview.h"
#include "NotepadSharpExtensions.h"
#include <filesystem>
#include <fstream>
#include <atomic>
#include <chrono>

// Immutable screen rows and native glyph coordinates; only one logical line
// is held during construction. All document-sized arrays are private spools.
class DiskLayout {
    struct Row { uint64_t position = 0,line = 0; };
    struct Line {
        uint64_t begin = 0,end = 0,row = 0,rows = 0,geometry = 0;
        int characters = 0,beforeEol = 0;
        double indent = 0;
    };
    std::filesystem::path directory_;
    std::shared_ptr<const StreamArtifacts::PrintSnapshot> source_;
    std::shared_ptr<DiskSyntax> syntax_;
    uint64_t rows_ = 0,lines_ = 0;
    template<class T> bool record(const char *file,uint64_t index,T &value,std::string &error) const {
        std::ifstream in(directory_/file,std::ios::binary);
        in.seekg(index*sizeof(T)); in.read(reinterpret_cast<char *>(&value),sizeof(T));
        if (in) return true;
        error = "读取全文屏幕排版缓存失败。"; return false;
    }
public:
    NSLayoutStamp stamp;
    std::string version;
    ~DiskLayout() { std::error_code ignored; std::filesystem::remove_all(directory_,ignored); }
    uint64_t rowCount() const { return rows_; }
    const std::shared_ptr<DiskSyntax> &syntax() const { return syntax_; }
    const std::shared_ptr<const StreamArtifacts::PrintSnapshot> &source() const { return source_; }
    static std::shared_ptr<DiskLayout> create(std::shared_ptr<const StreamArtifacts::PrintSnapshot> source,
        std::shared_ptr<DiskSyntax> syntax,const NSNativeLayoutPtr &native,const ResourceLimits &limits,
        DiskDocument::Progress &progress,std::string &error) {
        if (!source || !native) { error = "无法获取原生屏幕排版器。"; return {}; }
        auto result = std::make_shared<DiskLayout>();
        static std::atomic<uint64_t> sequence{0};
        result->directory_ = std::filesystem::temp_directory_path()/
            ("notepadsharp-layout-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+
             "-"+std::to_string(++sequence));
        std::filesystem::create_directory(result->directory_);
        result->source_ = std::move(source); result->syntax_ = std::move(syntax);
        std::ofstream rows(result->directory_/"rows",std::ios::binary),
            lines(result->directory_/"lines",std::ios::binary),geometry(result->directory_/"glyphs",std::ios::binary);
        uint64_t offset = 0,stored = 0;
        const uint64_t lineLimit = ResourceLimits::mib(limits.layoutLineMiB),
            diskLimit = ResourceLimits::mib(limits.layoutDiskMiB);
        std::string text,lineStyles;
        auto emit = [&]() {
            if (progress.cancel) { error = "已取消全文屏幕排版。"; return false; }
            const auto layout = native->measure(text,lineStyles,result->lines_);
            const uint64_t bytes = sizeof(Line)+layout.starts.size()*sizeof(Row)+layout.positions.size()*sizeof(double);
            if (bytes > diskLimit-stored) { error = "全文屏幕排版超出缓存磁盘预算，请在资源设置中调大。"; return false; }
            Line line{offset,offset+text.size(),result->rows_,layout.starts.size(),
                static_cast<uint64_t>(geometry.tellp()),layout.characters,layout.beforeEol,layout.indent};
            lines.write(reinterpret_cast<const char *>(&line),sizeof(line));
            for (int start : layout.starts) {
                const Row row{offset+static_cast<uint64_t>(start),result->lines_};
                rows.write(reinterpret_cast<const char *>(&row),sizeof(row)); ++result->rows_;
            }
            geometry.write(reinterpret_cast<const char *>(layout.positions.data()),layout.positions.size()*sizeof(double));
            if (!lines || !rows || !geometry) { error = "写入全文屏幕排版缓存失败。"; return false; }
            stored += bytes; offset += text.size(); ++result->lines_;
            text.clear(); lineStyles.clear(); return true;
        };
        // Keep CR until the next byte so a CRLF split across input blocks is one EOL.
        for (uint64_t at = 0;at < result->source_->size();) {
            std::string block;
            if (!result->source_->read(at,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,
                    result->source_->size()-at)),block,error)) return {};
            if (block.empty()) { error = "全文屏幕排版输入提前结束。"; return {}; }
            std::string blockStyles;
            if (result->syntax_ && !result->syntax_->styles(at,block.size(),blockStyles,error)) return {};
            at += block.size();
            for (size_t i = 0;i < block.size();++i) {
                const char ch = block[i];
                if (!text.empty() && text.back() == '\r' && ch != '\n' && !emit()) return {};
                text += ch;
                if (!blockStyles.empty()) lineStyles += blockStyles[i];
                if (text.size() > lineLimit) { error = "屏幕排版单行超出文本预算，请在资源设置中调大。"; return {}; }
                const auto n = text.size();
                const bool extended = native->unicodeLineEnds() &&
                    ((n >= 2 && text[n-2] == '\xc2' && ch == '\x85') ||
                     (n >= 3 && text[n-3] == '\xe2' && text[n-2] == '\x80' && (ch == '\xa8' || ch == '\xa9')));
                if ((ch == '\n' || extended) && !emit()) return {};
            }
            progress.bytes = at;
            if (progress.cancel) { error = "已取消全文屏幕排版。"; return {}; }
        }
        const bool finalCr = !text.empty() && text.back() == '\r';
        if (!emit() || (finalCr && !emit())) return {};
        return result;
    }
    bool rowAt(uint64_t row,uint64_t &position,std::string &error) const {
        Row entry;
        if (!record("rows",std::min(row,rows_-1),entry,error)) return false;
        position = entry.position; return true;
    }
    bool rowFromPosition(uint64_t position,uint64_t &row,std::string &error) const {
        uint64_t lo = 0,hi = rows_;
        while (lo+1 < hi) {
            const auto mid = lo+(hi-lo)/2; Row entry;
            if (!record("rows",mid,entry,error)) return false;
            if (entry.position <= position) lo = mid; else hi = mid;
        }
        row = lo; return true;
    }
    bool rowOfLine(uint64_t number,uint64_t &row,std::string &error) const {
        if (number >= lines_) { row = rows_; return true; }
        Line line; if (!record("lines",number,line,error)) return false;
        row = line.row; return true;
    }
    bool overview(DiskOverview &map,const std::vector<std::pair<uint64_t,uint64_t>> &hidden,
        DiskDocument::Progress &progress,std::string &error) const {
        map.pixels.fill(0); map.byteAxis = false; map.total = rows_;
        for (const auto &range : hidden) {
            uint64_t first = 0,last = 0;
            if (!rowOfLine(range.first,first,error) || !rowOfLine(range.second,last,error)) return false;
            map.total -= std::min(map.total-1,last-first);
        }
        std::ifstream rows(directory_/"rows",std::ios::binary),glyphs(directory_/"glyphs",std::ios::binary);
        Row current,next;
        if (!rows.read(reinterpret_cast<char *>(&current),sizeof(current))) { error = "读取地图排版失败。"; return false; }
        Line line; uint64_t lineNumber = UINT64_MAX,visible = 0; size_t hiddenIndex = 0;
        for (uint64_t r = 0;r < rows_;++r) {
            if (progress.cancel) { error = "文档地图生成已取消。"; return false; }
            const bool hasNext = r+1 < rows_;
            if (hasNext && !rows.read(reinterpret_cast<char *>(&next),sizeof(next))) {
                error = "读取地图屏幕行失败。"; return false;
            }
            while (hiddenIndex < hidden.size() && current.line >= hidden[hiddenIndex].second) ++hiddenIndex;
            const bool skip = hiddenIndex < hidden.size() && current.line >= hidden[hiddenIndex].first;
            if (!skip) {
                if (lineNumber != current.line) {
                    if (!record("lines",current.line,line,error)) return false;
                    lineNumber = current.line;
                }
                const auto stop = hasNext ? next.position : source_->size();
                std::string text;
                if (!source_->read(current.position,static_cast<size_t>(stop-current.position),text,error)) return false;
                const auto offset = current.position-line.begin;
                const auto count = std::min<uint64_t>(text.size(),line.characters-std::min<uint64_t>(offset,line.characters));
                std::vector<double> positions(count+1);
                glyphs.seekg(line.geometry+offset*sizeof(double));
                if (!glyphs.read(reinterpret_cast<char *>(positions.data()),positions.size()*sizeof(double))) {
                    error = "读取地图字形位置失败。"; return false;
                }
                const auto pixelRow = DiskOverview::scaled(visible++,map.total,DiskOverview::Rows);
                for (size_t p = 0;p < count;++p) {
                    const auto ch = static_cast<unsigned char>(text[p]);
                    if ((ch&0xc0) == 0x80 || ch <= 32) continue;
                    const auto x = positions[p]-positions.front()+(r > line.row ? line.indent : 0);
                    const auto col = static_cast<size_t>(std::clamp(x/std::max(1,stamp.width)*DiskOverview::Columns,
                        0.,double(DiskOverview::Columns-1)));
                    map.pixels[pixelRow*DiskOverview::Columns+col] = ch >= '0' && ch <= '9' ? 2 :
                        ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch >= 128) ? 1 : 3;
                }
            }
            if (hasNext) current = next;
        }
        map.version = version; return true;
    }
    bool page(const DiskDocument &document,uint64_t raw,DiskDocument::Page &page,
        std::vector<NSLineLayout> &projection,DiskDocument::Progress &progress,std::string &error) const {
        uint64_t utf8 = 0,row = 0,begin = 0,beginRaw = 0;
        if (!source_->utf8Position(raw,utf8,progress,error) || !rowFromPosition(utf8,row,error) ||
            !rowAt(row,begin,error) || !source_->sourcePosition(begin,beginRaw,progress,error) ||
            !document.textPage(beginRaw,page,error)) return false;
        uint64_t end = 0,lastRow = 0,endRaw = 0;
        if (!source_->utf8Position(page.end,end,progress,error)) return false;
        if (page.end != document.size()) {
            if (!rowFromPosition(end,lastRow,error) || !rowAt(lastRow,end,error)) return false;
            if (end <= begin) {
                if (row+1 >= rows_) end = source_->size();
                else if (!rowAt(row+1,end,error)) return false;
            }
        }
        if (!source_->sourcePosition(end,endRaw,progress,error) ||
            !document.read(beginRaw,static_cast<size_t>(endRaw-beginRaw),page.bytes,error) ||
            !source_->read(begin,static_cast<size_t>(end-begin),page.text,error)) return false;
        page.begin = beginRaw; page.end = endRaw; projection.clear();
        Row first; if (!record("rows",row,first,error)) return false;
        std::ifstream glyphs(directory_/"glyphs",std::ios::binary),
            lineInput(directory_/"lines",std::ios::binary),rowInput(directory_/"rows",std::ios::binary);
        lineInput.seekg(first.line*sizeof(Line));
        for (uint64_t number = first.line;number < lines_;++number) {
            if (progress.cancel) { error = "已取消分页排版投影。"; return false; }
            Line line;
            if (!lineInput.read(reinterpret_cast<char *>(&line),sizeof(line))) {
                error = "读取分页行排版失败。"; return false;
            }
            if (line.begin >= end && number != first.line) break;
            const uint64_t start = std::max(begin,line.begin),stop = std::min(end,line.end);
            NSLineLayout part;
            part.line = number-first.line; part.continuation = start != line.begin; part.indent = line.indent;
            const uint64_t offset = start-line.begin;
            part.characters = static_cast<int>(std::min<uint64_t>(stop-line.begin,line.characters)-std::min<uint64_t>(offset,line.characters));
            part.beforeEol = static_cast<int>(std::min<uint64_t>(stop-line.begin,line.beforeEol)-std::min<uint64_t>(offset,line.beforeEol));
            part.starts.push_back(0);
            const auto firstRow = std::max(line.row,row);
            rowInput.seekg(firstRow*sizeof(Row));
            for (uint64_t n = firstRow;n < line.row+line.rows;++n) {
                Row entry;
                if (!rowInput.read(reinterpret_cast<char *>(&entry),sizeof(entry))) {
                    error = "读取分页屏幕行失败。"; return false;
                }
                if (entry.position >= stop) break;
                if (entry.position > start && entry.position < stop)
                    part.starts.push_back(static_cast<int>(entry.position-start));
            }
            part.positions.resize(part.characters+1);
            glyphs.seekg(line.geometry+offset*sizeof(double));
            glyphs.read(reinterpret_cast<char *>(part.positions.data()),part.positions.size()*sizeof(double));
            if (!glyphs) { error = "读取分页字形位置失败。"; return false; }
            const double origin = part.positions.front();
            part.origin = origin;
            for (auto &position : part.positions) position -= origin;
            projection.push_back(std::move(part));
            if (stop == end) break;
        }
        return !progress.cancel;
    }
};

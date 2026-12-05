#include "DiskSyntax.h"
#include "NativeLanguages.h"
#include "ILexer.h"
#include "Scintilla.h"
#include "Lexilla.h"
#include "DocumentMemory.h"
#include <algorithm>
#include <climits>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <random>
#include <stdexcept>
#include <functional>
#include <unordered_set>

namespace {
namespace fs = std::filesystem;
constexpr size_t Block = 64*1024;
struct LineRecord { uint64_t start; int32_t level = SC_FOLDLEVELBASE, state = 0; };
static_assert(sizeof(LineRecord) == 16);
class CachedFile {
    mutable std::fstream file_;
    mutable std::array<char,Block> bytes_{};
    mutable uint64_t cached_ = UINT64_MAX;
    mutable size_t length_ = 0;
    mutable bool dirty_ = false;
    uint64_t size_;
    bool writable_;
    std::function<void(uint64_t,size_t,char *)> inherited_;
    mutable std::unordered_set<uint64_t> materialized_;
    void block(uint64_t position) const {
        const auto begin = position/Block*Block;
        if (begin == cached_) return;
        flush();
        cached_ = begin;
        length_ = static_cast<size_t>(std::min<uint64_t>(Block,size_-begin));
        if (inherited_ && !materialized_.count(begin)) inherited_(begin,length_,bytes_.data());
        else {
            file_.clear(); file_.seekg(static_cast<std::streamoff>(begin));
            file_.read(bytes_.data(),static_cast<std::streamsize>(length_));
            if (file_.gcount() != static_cast<std::streamsize>(length_))
                throw std::runtime_error("语法快照读取失败。");
        }
    }
public:
    CachedFile(const fs::path &path,uint64_t size,bool writable,
        std::function<void(uint64_t,size_t,char *)> inherited = {})
        : size_(size),writable_(writable),inherited_(std::move(inherited)) {
        if (!path.empty()) {
            file_.open(path,std::ios::binary|std::ios::in|(writable ? std::ios::out : std::ios::openmode{}));
            if (!file_) throw std::runtime_error("无法打开语法快照。");
        }
    }
    ~CachedFile() { try { flush(); } catch (...) {} }
    void flush() const {
        if (!dirty_) return;
        file_.clear(); file_.seekp(static_cast<std::streamoff>(cached_));
        file_.write(bytes_.data(),static_cast<std::streamsize>(length_)); file_.flush();
        if (!file_) throw std::runtime_error("语法快照写入失败。");
        materialized_.insert(cached_);
        dirty_ = false;
    }
    char at(uint64_t position) const {
        if (position >= size_) return '\0';
        block(position); return bytes_[static_cast<size_t>(position-cached_)];
    }
    void read(uint64_t begin,size_t count,char *out) const {
        if (begin > size_ || count > size_-begin) throw std::runtime_error("语法快照范围无效。");
        while (count) {
            block(begin);
            const auto offset = static_cast<size_t>(begin-cached_);
            const auto take = std::min(count,length_-offset);
            std::memcpy(out,bytes_.data()+offset,take);
            out += take; begin += take; count -= take;
        }
    }
    void write(uint64_t begin,size_t count,const char *in,int fill = -1) {
        if (!writable_ || begin > size_ || count > size_-begin)
            throw std::runtime_error("语法样式范围无效。");
        while (count) {
            block(begin);
            const auto offset = static_cast<size_t>(begin-cached_);
            const auto take = std::min(count,length_-offset);
            if (fill >= 0) std::memset(bytes_.data()+offset,fill,take);
            else { std::memcpy(bytes_.data()+offset,in,take); in += take; }
            dirty_ = true; begin += take; count -= take;
        }
    }
};
bool continuation(char c) { return (static_cast<unsigned char>(c)&0xc0) == 0x80; }
}

struct DiskSyntax::Storage final : Scintilla::IDocument,Lexilla::DocumentMemory {
    std::shared_ptr<const StreamArtifacts::PrintSnapshot> snapshot;
    fs::path directory;
    std::unique_ptr<CachedFile> text,colour,records;
    uint64_t lines = 0,styling = 0;
    uint64_t restart = 0,analysedEnd = 0,indexedBytes = 0;
    mutable uint64_t previousLine = 0;
    mutable std::mutex mutex;
    DiskDocument::Progress *progress = nullptr;
    Options options;
    SyntaxConfiguration configuration;
    std::shared_ptr<Scintilla::ILexer5> lexer;
    std::shared_ptr<std::mutex> lexerMutex = std::make_shared<std::mutex>();
    std::shared_ptr<std::atomic<uint64_t>> lexerGeneration = std::make_shared<std::atomic<uint64_t>>(0);
    uint64_t generation = 0;
    int status = SC_STATUS_OK,tabWidth = 4;
    mutable std::string failure;
    ~Storage() {
        records.reset(); colour.reset(); text.reset();
        if (!directory.empty()) { std::error_code ec; fs::remove_all(directory,ec); }
    }
    void check() const {
        if (progress && progress->cancel) {
            failure = "已取消全文语法分析。"; throw std::runtime_error(failure);
        }
    }
    void CheckTokenAllocation(Sci_PositionU bytes) const override {
        check();
        if (options.maxTokenBytes && bytes > options.maxTokenBytes) {
            failure = "词法分析器的单个标记超过内存限额。"; throw std::runtime_error(failure);
        }
    }
    LineRecord record(uint64_t line) const {
        LineRecord result{};
        if (line >= lines) { result.start = snapshot->size(); return result; }
        records->read(line*sizeof(result),sizeof(result),reinterpret_cast<char *>(&result));
        return result;
    }
    void record(uint64_t line,const LineRecord &value) {
        if (line < lines) records->write(line*sizeof(value),sizeof(value),reinterpret_cast<const char *>(&value));
    }
    int SCI_METHOD Version() const override { return Scintilla::dvRelease4; }
    void SCI_METHOD SetErrorStatus(int value) override { status = value; }
    Sci_Position SCI_METHOD Length() const override { return static_cast<Sci_Position>(snapshot->size()); }
    void SCI_METHOD GetCharRange(char *buffer,Sci_Position position,Sci_Position count) const override {
        check();
        // Scintilla leaves the caller's buffer untouched for invalid ranges.
        // Some lexers request a short header at EOF with a zeroed local buffer.
        if (position < 0 || count <= 0 || position > Length() || count > Length()-position) return;
        text->read(position,static_cast<size_t>(count),buffer);
        if (progress) progress->bytes.store(std::max<uint64_t>(progress->bytes.load(),position+count));
    }
    char SCI_METHOD StyleAt(Sci_Position position) const override {
        return position < 0 ? '\0' : colour->at(position);
    }
    Sci_Position SCI_METHOD LineFromPosition(Sci_Position position) const override {
        if (position <= 0) return 0;
        const auto target = std::min<uint64_t>(position,snapshot->size());
        const auto current = record(previousLine).start;
        if (target >= current) {
            if (previousLine+1 == lines) return previousLine;
            const auto next = record(previousLine+1).start;
            if (target < next) return previousLine;
            if (previousLine+2 == lines || target < record(previousLine+2).start)
                return ++previousLine;
        }
        uint64_t low = 0,high = lines;
        while (low+1 < high) {
            const auto middle = low+(high-low)/2;
            if (record(middle).start <= target) low = middle; else high = middle;
        }
        previousLine = low; return low;
    }
    Sci_Position SCI_METHOD LineStart(Sci_Position line) const override {
        return line < 0 ? 0 : static_cast<Sci_Position>(record(line).start);
    }
    int SCI_METHOD GetLevel(Sci_Position line) const override { return line < 0 ? SC_FOLDLEVELBASE : record(line).level; }
    int SCI_METHOD SetLevel(Sci_Position line,int level) override {
        check(); auto value = record(line); const auto old = value.level; value.level = level; record(line,value); return old;
    }
    int SCI_METHOD GetLineState(Sci_Position line) const override { return line < 0 ? 0 : record(line).state; }
    int SCI_METHOD SetLineState(Sci_Position line,int state) override {
        check(); auto value = record(line); const auto old = value.state; value.state = state; record(line,value); return old;
    }
    void SCI_METHOD StartStyling(Sci_Position position) override {
        if (position < 0) throw std::runtime_error("语法样式位置无效。");
        styling = position;
    }
    bool SCI_METHOD SetStyleFor(Sci_Position count,char style) override {
        check();
        if (count < 0) throw std::runtime_error("语法样式长度无效。");
        colour->write(styling,count,nullptr,static_cast<unsigned char>(style)); styling += count; return true;
    }
    bool SCI_METHOD SetStyles(Sci_Position count,const char *styles) override {
        check();
        if (count < 0) throw std::runtime_error("语法样式长度无效。");
        colour->write(styling,count,styles); styling += count; return true;
    }
    void SCI_METHOD DecorationSetCurrentIndicator(int) override {}
    void SCI_METHOD DecorationFillRange(Sci_Position,int,Sci_Position) override {}
    uint64_t invalidatedFrom = UINT64_MAX;
    void SCI_METHOD ChangeLexerState(Sci_Position begin,Sci_Position) override {
        if (begin >= 0) invalidatedFrom = std::min<uint64_t>(invalidatedFrom,begin);
    }
    int SCI_METHOD CodePage() const override { return SC_CP_UTF8; }
    bool SCI_METHOD IsDBCSLeadByte(char) const override { return false; }
    const char *SCI_METHOD BufferPointer() override { throw std::runtime_error("词法分析器要求整篇文档驻留内存。"); }
    int SCI_METHOD GetLineIndentation(Sci_Position line) override {
        int columns = 0;
        for (auto position = LineStart(line);position < LineEnd(line);++position) {
            if (position%Block == 0) check();
            const auto c = text->at(position);
            if (c == ' ') { if (columns == INT_MAX) return columns; ++columns; }
            else if (c == '\t') {
                if (columns > INT_MAX-tabWidth) return INT_MAX;
                columns += tabWidth-columns%tabWidth;
            } else break;
        }
        return columns;
    }
    Sci_Position SCI_METHOD LineEnd(Sci_Position line) const override {
        auto end = LineStart(line+1); const auto begin = LineStart(line);
        if (end > begin && text->at(end-1) == '\n') --end;
        if (end > begin && text->at(end-1) == '\r') --end;
        return end;
    }
    Sci_Position SCI_METHOD GetRelativePosition(Sci_Position position,Sci_Position offset) const override {
        if (position < 0 || position > Length()) return -1;
        while (offset > 0) {
            if (position == Length()) return -1;
            ++position; while (position < Length() && continuation(text->at(position))) ++position;
            --offset; if (position%Block < 4) check();
        }
        while (offset < 0) {
            if (!position) return -1;
            --position; while (position && continuation(text->at(position))) --position;
            ++offset; if (position%Block < 4) check();
        }
        return position;
    }
    int SCI_METHOD GetCharacterAndWidth(Sci_Position position,Sci_Position *width) const override {
        // StyleContext reads one sentinel past EOF and must advance over it.
        if (position < 0 || position >= Length()) { if (width) *width = 1; return 0; }
        const auto first = static_cast<unsigned char>(text->at(position));
        if (continuation(static_cast<char>(first))) { if (width) *width = 1; return 0xdc80+first; }
        const int length = first < 0x80 ? 1 : first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
        uint32_t cp = first&(length == 1 ? 0xff : length == 2 ? 0x1f : length == 3 ? 0xf : 7);
        for (int n = 1;n < length;++n) cp = (cp<<6)|(static_cast<unsigned char>(text->at(position+n))&63);
        if (width) *width = length;
        return cp;
    }
};

DiskSyntax::DiskSyntax(std::unique_ptr<Storage> storage) : storage_(std::move(storage)) {}
DiskSyntax::~DiskSyntax() = default;
std::shared_ptr<DiskSyntax> DiskSyntax::create(std::shared_ptr<const StreamArtifacts::PrintSnapshot> source,
    const SyntaxConfiguration &configuration,const Options &options,DiskDocument::Progress &progress,std::string &error,
    const std::shared_ptr<DiskSyntax> &previous) {
    error.clear();
    try {
        if (!source || source->size() > static_cast<uint64_t>(std::numeric_limits<Sci_Position>::max()))
            throw std::runtime_error("全文语法快照超过平台位置范围。");
        auto data = std::make_unique<Storage>();
        data->snapshot = std::move(source); data->progress = &progress; data->options = options;
        data->configuration = configuration;
        if (configuration.tabWidth < 1 || configuration.tabWidth > 256)
            throw std::runtime_error("TAB 宽度必须在 1–256 之间。");
        data->tabWidth = configuration.tabWidth;
        data->check();
        std::random_device random;
        for (int attempt = 0;attempt < 32;++attempt) {
            auto path = fs::u8path(data->snapshot->path()).parent_path()/
                ("syntax-"+std::to_string(random())+"-"+std::to_string(random()));
            std::error_code ec;
            if (fs::create_directory(path,ec)) { data->directory = path; break; }
        }
        if (data->directory.empty()) throw std::runtime_error("无法创建语法快照目录。");
        data->text = std::make_unique<CachedFile>(fs::path{},data->snapshot->size(),false,
            [snapshot = data->snapshot](uint64_t p,size_t n,char *out) {
                std::string bytes,error;
                if (!snapshot->read(p,n,bytes,error)) throw std::runtime_error(error);
                std::memcpy(out,bytes.data(),n);
            });
        const auto tablePath = data->directory/"lines.bin",stylePath = data->directory/"styles.bin";
        uint64_t changeBegin = 0,oldEnd = 0,newEnd = 0,firstLine = 0,oldTailLine = 0,tailLine = 0,scanBegin = 0;
        uint64_t scanEnd = data->snapshot->size();
        bool incremental = previous && data->snapshot->changeFrom(*previous->source(),changeBegin,oldEnd,newEnd);
        bool compatible = false;
        std::unique_lock<std::mutex> lexerLock;
        if (previous) {
            auto &old = *previous->storage_;
            // Validate the private lexer generation while holding its lock,
            // and retain the lock through analysis. A concurrent branch must
            // not mutate the caches between this check and Lex/Fold.
            lexerLock = std::unique_lock<std::mutex>(*old.lexerMutex);
            std::lock_guard<std::mutex> lock(old.mutex);
            const auto &c = old.configuration;
            compatible = c.lexer == configuration.lexer && c.keywords == configuration.keywords &&
                c.properties == configuration.properties && c.custom == configuration.custom &&
                c.tabWidth == configuration.tabWidth && old.options.maxTokenBytes == options.maxTokenBytes &&
                old.options.udl.nesting == options.udl.nesting && old.options.udl.states == options.udl.states;
            if (incremental) {
                firstLine = old.LineFromPosition(changeBegin); if (firstLine) --firstLine;
                scanBegin = old.record(firstLine).start;
                oldTailLine = std::min<uint64_t>(old.lines,old.LineFromPosition(oldEnd)+2);
                const auto oldTail = old.record(oldTailLine).start;
                scanEnd = oldTail-oldEnd+newEnd;
            }
            // An interrupted or superseded analysis may have changed Lexilla's
            // private caches. Only the last complete generation may seed a run.
            if (compatible && old.generation == old.lexerGeneration->load()) {
                data->lexer = old.lexer; data->lexerMutex = old.lexerMutex;
                data->lexerGeneration = old.lexerGeneration;
            } else { compatible = false; lexerLock.unlock(); }
        }
        std::ofstream table(tablePath,std::ios::binary|std::ios::trunc);
        if (!table) throw std::runtime_error("无法创建语法行索引。");
        data->lines = firstLine;
        table.seekp(static_cast<std::streamoff>(firstLine*sizeof(LineRecord)));
        const auto append = [&](uint64_t start) {
            if ((options.maxLines && data->lines >= options.maxLines) ||
                (options.maxStorageBytes && (data->snapshot->size() > options.maxStorageBytes ||
                    (data->lines+1) > (options.maxStorageBytes-data->snapshot->size())/sizeof(LineRecord))))
                throw std::runtime_error("全文语法分析超过磁盘或行数限额。");
            const LineRecord value{start};
            table.write(reinterpret_cast<const char *>(&value),sizeof(value)); ++data->lines;
            if (!table) throw std::runtime_error("语法行索引写入失败。");
        };
        append(scanBegin);
        std::array<char,Block> buffer{};
        bool cr = false;
        const auto appendBoundary = [&](uint64_t p) {
            if (!incremental || oldTailLine == previous->lineCount() || p < scanEnd) append(p);
        };
        for (uint64_t begin = scanBegin;begin < scanEnd;) {
            data->check();
            const auto count = static_cast<size_t>(std::min<uint64_t>(Block,scanEnd-begin));
            data->text->read(begin,count,buffer.data());
            for (size_t n = 0;n < count;++n) {
                const auto c = buffer[n];
                const auto position = begin+n;
                if (cr) { appendBoundary(c == '\n' ? position+1 : position); cr = false; if (c == '\n') continue; }
                if (c == '\r') cr = true;
                else if (c == '\n') appendBoundary(position+1);
            }
            begin += count; progress.bytes = begin;
        }
        if (cr) appendBoundary(scanEnd);
        data->indexedBytes = scanEnd-scanBegin;
        tailLine = data->lines;
        if (incremental) data->lines += previous->lineCount()-oldTailLine;
        if ((options.maxLines && data->lines > options.maxLines) ||
            (options.maxStorageBytes && (data->snapshot->size() > options.maxStorageBytes ||
                data->lines > (options.maxStorageBytes-data->snapshot->size())/sizeof(LineRecord))))
            throw std::runtime_error("全文语法分析超过磁盘或行数限额。");
        table.close();
        fs::resize_file(tablePath,data->lines*sizeof(LineRecord));
        std::ofstream styles(stylePath,std::ios::binary|std::ios::trunc);
        if (!styles) throw std::runtime_error("无法创建语法样式快照。");
        styles.close(); fs::resize_file(stylePath,data->snapshot->size());
        auto recordReader = incremental ? std::function<void(uint64_t,size_t,char *)>(
            [previous,firstLine,tailLine,oldTailLine,oldEnd,newEnd,tablePath,compatible](uint64_t p,size_t n,char *out) {
                std::lock_guard<std::mutex> lock(previous->storage_->mutex);
                for (size_t offset = 0;offset < n;) {
                    const auto line = (p+offset)/sizeof(LineRecord);
                    LineRecord value;
                    if (line < firstLine || line >= tailLine) {
                        value = previous->storage_->record(line < firstLine ? line : line-tailLine+oldTailLine);
                        if (line >= tailLine) value.start = value.start-oldEnd+newEnd;
                        if (!compatible) { value.state = 0; value.level = SC_FOLDLEVELBASE; }
                    } else {
                        const auto take = std::min<uint64_t>(n-offset,(tailLine-line)*sizeof(LineRecord));
                        std::ifstream in(tablePath,std::ios::binary);
                        in.seekg(static_cast<std::streamoff>(line*sizeof(LineRecord)));
                        if (!in.read(out+offset,take)) throw std::runtime_error("局部行索引读取失败。");
                        offset += take; continue;
                    }
                    std::memcpy(out+offset,&value,sizeof(value));
                    offset += sizeof(value);
                }
            }) : std::function<void(uint64_t,size_t,char *)>{};
        data->records = std::make_unique<CachedFile>(tablePath,data->lines*sizeof(LineRecord),true,recordReader);
        std::function<void(uint64_t,size_t,char *)> styleReader;
        if (incremental && compatible) styleReader = [previous,changeBegin,oldEnd,newEnd](uint64_t p,size_t n,char *out) {
            std::lock_guard<std::mutex> lock(previous->storage_->mutex);
            while (n) {
                const auto end = p < changeBegin ? changeBegin : p < newEnd ? newEnd : UINT64_MAX;
                const auto take = static_cast<size_t>(std::min<uint64_t>(n,end-p));
                if (p >= changeBegin && p < newEnd) std::memset(out,0,take);
                else previous->storage_->colour->read(p < changeBegin ? p : p-newEnd+oldEnd,take,out);
                p += take; n -= take; out += take;
            }
        };
        data->colour = std::make_unique<CachedFile>(stylePath,data->snapshot->size(),true,styleReader);
        Sci_Position restart = 0;
        if (incremental && compatible) restart = scanBegin;
        else if (previous && compatible) {
            auto &old = *previous->storage_;
            std::lock_guard<std::mutex> lock(old.mutex);
                uint64_t prefix = 0;
                std::array<char,Block> before{},after{};
                const auto common = std::min(old.snapshot->size(),data->snapshot->size());
                while (prefix < common) {
                    data->check();
                    const auto count = static_cast<size_t>(std::min<uint64_t>(Block,common-prefix));
                    old.text->read(prefix,count,before.data()); data->text->read(prefix,count,after.data());
                    size_t n = 0; while (n < count && before[n] == after[n]) ++n;
                    prefix += n; if (n != count) break;
                }
                // Revisit the line before the first changed line. Lexers may
                // backtrack farther using the preserved styles and line states.
                auto line = data->LineFromPosition(prefix);
                if (line) --line;
                restart = data->LineStart(line);
                for (uint64_t p = 0;p < static_cast<uint64_t>(restart);) {
                    data->check();
                    const auto count = static_cast<size_t>(std::min<uint64_t>(Block,restart-p));
                    old.colour->read(p,count,before.data()); data->colour->write(p,count,before.data()); p += count;
                }
                for (Sci_Position n = 0;n < line;++n) {
                    if (n%4096 == 0) data->check();
                    const auto record = old.record(n);
                    if (record.start != data->record(n).start) throw std::runtime_error("增量语法前缀行索引不一致。");
                    data->record(n,record);
                }
        }
        if (!data->lexer) {
            auto *rawLexer = configuration.custom ? createCustomLexer(*configuration.custom,options.udl) : createLanguageLexer(configuration.lexer,options.udl);
            if (!rawLexer) throw std::runtime_error("没有对应的词法分析器。");
            data->lexer = std::shared_ptr<Scintilla::ILexer5>(rawLexer,[](Scintilla::ILexer5 *lexer) { lexer->Release(); });
            for (const auto &property : configuration.properties) data->lexer->PropertySet(property.first.c_str(),property.second.c_str());
            for (size_t n = 0;n < configuration.keywords.size();++n) data->lexer->WordListSet(n,configuration.keywords[n].c_str());
            configureSyntaxSubstyles(data->lexer.get(),configuration);
        }
        if (data->Length()) {
            if (!lexerLock.owns_lock()) lexerLock = std::unique_lock<std::mutex>(*data->lexerMutex);
            data->generation = ++*data->lexerGeneration;
            data->restart = restart;
            const bool portable = configuration.custom || configuration.lexer == "go" ||
                configuration.lexer == "swift" || configuration.lexer == "kotlin";
            // A complete unchanged block, matching continuation/fold state and
            // no lexer invalidation is the stopping boundary. Global definitions
            // (C/C++ macros, raw terminators) may invalidate the entire suffix.
            bool converge = incremental && compatible;
            uint64_t position = restart;
            while (position < data->snapshot->size()) {
                data->check();
                uint64_t end = data->snapshot->size();
                if (converge) {
                    const auto target = std::min<uint64_t>(end,std::max<uint64_t>(scanEnd,position+Block));
                    const auto line = data->LineFromPosition(target);
                    end = data->record(line+1).start;
                }
                const int style = position ? data->StyleAt(position-1) : 0;
                data->invalidatedFrom = UINT64_MAX;
                data->lexer->Lex(position,end-position,style,data.get());
                if (data->status == SC_STATUS_OK) data->lexer->Fold(position,end-position,style,data.get());
                if (!portable && data->invalidatedFrom < end) converge = false;
                data->analysedEnd = end;
                if (data->status != SC_STATUS_OK) break;
                bool equal = converge && end > scanEnd && data->invalidatedFrom >= end;
                if (equal) {
                    const auto first = std::max<uint64_t>(tailLine,data->LineFromPosition(position));
                    const auto last = data->LineFromPosition(end);
                    for (auto line = first;equal && line < last;++line) {
                        const auto value = data->record(line);
                        std::lock_guard<std::mutex> lock(previous->storage_->mutex);
                        const auto old = previous->storage_->record(line-tailLine+oldTailLine);
                        equal = value.state == old.state && value.level == old.level;
                    }
                    const auto from = std::max<uint64_t>(scanEnd,position);
                    std::array<char,Block> before{},after{};
                    for (uint64_t p = from;equal && p < end;) {
                        const auto n = static_cast<size_t>(std::min<uint64_t>(Block,end-p));
                        data->colour->read(p,n,after.data());
                        std::lock_guard<std::mutex> lock(previous->storage_->mutex);
                        previous->storage_->colour->read(p-newEnd+oldEnd,n,before.data());
                        equal = std::memcmp(before.data(),after.data(),n) == 0; p += n;
                    }
                }
                if (equal) break;
                position = end;
            }
            // Shifted suffix records are valid, while private line-numbered
            // caches need rebuilding before a later edit enters that suffix.
            if (!portable && incremental && data->lines != previous->lineCount() &&
                data->analysedEnd < data->snapshot->size()) ++*data->lexerGeneration;
        }
        data->check();
        if (data->status != SC_STATUS_OK)
            throw std::runtime_error(data->failure.empty() ? "全文词法分析失败；未发布部分样式。" : data->failure);
        data->records->flush(); data->colour->flush(); data->progress = nullptr;
        return std::shared_ptr<DiskSyntax>(new DiskSyntax(std::move(data)));
    } catch (const std::exception &e) { error = e.what(); return {}; }
}
uint64_t DiskSyntax::size() const { return storage_->snapshot->size(); }
uint64_t DiskSyntax::lineCount() const { return storage_->lines; }
uint64_t DiskSyntax::restartPosition() const { return storage_->restart; }
uint64_t DiskSyntax::analysedEnd() const { return storage_->analysedEnd; }
uint64_t DiskSyntax::indexedBytes() const { return storage_->indexedBytes; }
const std::shared_ptr<const StreamArtifacts::PrintSnapshot> &DiskSyntax::source() const { return storage_->snapshot; }
bool DiskSyntax::styles(uint64_t begin,size_t count,std::string &out,std::string &error) const {
    error.clear();
    try {
        std::lock_guard<std::mutex> lock(storage_->mutex);
        if (count > Block*16) throw std::runtime_error("样式读取超过 1 MiB 窗口。");
        std::string value(count,'\0'); storage_->colour->read(begin,count,value.data());
        out = std::move(value); return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
bool DiskSyntax::line(uint64_t number,uint64_t &begin,uint64_t &end,int &level,std::string &error) const {
    error.clear();
    try {
        std::lock_guard<std::mutex> lock(storage_->mutex);
        if (number >= lineCount()) throw std::runtime_error("语法行号超出范围。");
        const auto value = storage_->record(number);
        begin = value.start; end = storage_->record(number+1).start; level = value.level; return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
bool DiskSyntax::lineFromPosition(uint64_t position,uint64_t &number,std::string &error) const {
    error.clear();
    try {
        std::lock_guard<std::mutex> lock(storage_->mutex);
        if (position > size()) throw std::runtime_error("语法位置超出范围。");
        number = storage_->LineFromPosition(position); return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
bool DiskSyntax::foldRange(uint64_t number,uint64_t &begin,uint64_t &end,std::string &error,DiskDocument::Progress *progress) const {
    error.clear();
    try {
        if (progress && progress->cancel) throw std::runtime_error("已取消折叠导航。");
        std::lock_guard<std::mutex> lock(storage_->mutex);
        const auto header = storage_->record(number);
        if (number >= lineCount() || !(header.level&SC_FOLDLEVELHEADERFLAG))
            throw std::runtime_error("当前行不是折叠标题。");
        auto next = number+1;
        while (next < lineCount()) {
            if (progress && next%4096 == 0) {
                if (progress->cancel) throw std::runtime_error("已取消折叠导航。");
                progress->bytes = storage_->record(next).start;
            }
            const auto level = storage_->record(next).level;
            if ((level&SC_FOLDLEVELNUMBERMASK) <= (header.level&SC_FOLDLEVELNUMBERMASK) &&
                !(level&SC_FOLDLEVELWHITEFLAG)) break;
            ++next;
        }
        begin = storage_->record(number+1).start; end = storage_->record(next).start; return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
bool DiskSyntax::nextHeader(uint64_t position,bool backwards,uint64_t &number,std::string &error,DiskDocument::Progress *progress) const {
    error.clear();
    try {
        if (progress && progress->cancel) throw std::runtime_error("已取消折叠导航。");
        std::lock_guard<std::mutex> lock(storage_->mutex);
        if (position > size()) throw std::runtime_error("语法位置超出范围。");
        auto current = static_cast<uint64_t>(storage_->LineFromPosition(position));
        while (backwards ? current > 0 : current+1 < lineCount()) {
            if (progress && current%4096 == 0) {
                if (progress->cancel) throw std::runtime_error("已取消折叠导航。");
                progress->bytes = storage_->record(current).start;
            }
            if (backwards) --current; else ++current;
            if (storage_->record(current).level&SC_FOLDLEVELHEADERFLAG) { number = current; return true; }
        }
        error = "没有更多折叠标题。"; return false;
    } catch (const std::exception &e) { error = e.what(); return false; }
}

#include "App.h"
#include "FolderSearch.h"
#include "Scintilla.h"
#include "TextEncoding.h"
#include "AtomicFile.h"
#include "SessionArchive.h"
#include "TabColours.h"
#include "DocumentNames.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <set>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif
namespace fs = std::filesystem;
namespace {
bool writePagedDetails(std::ostream &out,const PagedSession &state,const ResourceLimits &limits) {
    for (const auto &view : state.views) {
        for (const auto &range : view.selections.ranges)
            if (range.anchorByte > 3 || range.caretByte > 3) return false;
        if (view.selections.rectangle.anchorByte > 3 || view.selections.rectangle.caretByte > 3) return false;
        out << view.selections.ranges.size() << ' ' << view.selections.main << ' ' << view.folds.size() << '\n';
        for (const auto &range : view.selections.ranges)
            out << range.anchor << ' ' << range.caret << ' ' << range.anchorSpace << ' ' << range.caretSpace << ' '
                << range.anchorByte << ' ' << range.caretByte << '\n';
        const auto &r = view.selections.rectangle;
        out << view.selections.mode << ' ' << r.anchor << ' ' << r.caret << ' ' << r.anchorSpace << ' ' << r.caretSpace << ' '
            << r.anchorByte << ' ' << r.caretByte << '\n';
        out << view.virtualSpace << ' ' << view.multiPaste << ' ' << view.wrap << ' ' << view.zoom << ' ' << view.multipleTyping << '\n';
        for (const auto &fold : view.folds) out << fold.line << ' ' << fold.begin << ' ' << fold.end << '\n';
    }
    out << state.modified << ' ' << state.hasSyntax << '\n';
    if (!state.hasSyntax) return bool(out);
    const auto &syntax = state.syntax;
    out << std::quoted(syntax.lexer) << ' ' << syntax.tabWidth << '\n';
    for (const auto &words : syntax.keywords) out << std::quoted(words) << '\n';
    out << syntax.properties.size() << '\n';
    for (const auto &property : syntax.properties) out << std::quoted(property.first) << ' ' << std::quoted(property.second) << '\n';
    return writeCustomLanguages(out,syntax.custom ? std::vector<CustomLanguage>{*syntax.custom} : std::vector<CustomLanguage>{},limits);
}
bool readPagedDetails(std::istream &in,PagedSession &state,const ResourceLimits &limits,bool shape,bool byteEndpoints) {
    for (auto &view : state.views) {
        view.details = true;
        size_t selections = 0,folds = 0;
        if (!(in >> selections >> view.selections.main >> folds) || selections > size_t(limits.selectionCount) ||
            (selections ? view.selections.main >= selections : view.selections.main != 0) ||
            folds > size_t(limits.syntaxFolds) || (view.hex && (selections || folds))) return false;
        for (size_t n = 0;n < selections;++n) {
            DiskSelection range;
            if (!(in >> range.anchor >> range.caret) || range.anchor > INT64_MAX || range.caret > INT64_MAX) return false;
            if (shape && (!(in >> range.anchorSpace >> range.caretSpace) ||
                range.anchorSpace > INT32_MAX || range.caretSpace > INT32_MAX)) return false;
            if (byteEndpoints && (!(in >> range.anchorByte >> range.caretByte) ||
                range.anchorByte > 3 || range.caretByte > 3)) return false;
            view.selections.ranges.push_back(range);
        }
        if (shape) {
            auto &r = view.selections.rectangle;
            if (!(in >> view.selections.mode >> r.anchor >> r.caret >> r.anchorSpace >> r.caretSpace) ||
                view.selections.mode < 0 || view.selections.mode > SC_SEL_THIN || r.anchor > INT64_MAX ||
                r.caret > INT64_MAX || r.anchorSpace > INT32_MAX || r.caretSpace > INT32_MAX ||
                (view.hex && view.selections.mode != SC_SEL_STREAM)) return false;
            if (byteEndpoints && (!(in >> r.anchorByte >> r.caretByte) || r.anchorByte > 3 || r.caretByte > 3)) return false;
            if (!(in >> view.virtualSpace >> view.multiPaste >> view.wrap >> view.zoom >> view.multipleTyping) ||
                view.virtualSpace < 0 || view.virtualSpace > 7 || view.multiPaste < 0 || view.multiPaste > SC_MULTIPASTE_EACH ||
                view.wrap < 0 || view.wrap > SC_WRAP_WHITESPACE || view.zoom < -10 || view.zoom > 100) return false;
        }
        uint64_t previous = 0;
        for (size_t n = 0;n < folds;++n) {
            PagedFoldState fold;
            if (!(in >> fold.line >> fold.begin >> fold.end) || (n && fold.line <= previous) ||
                fold.begin >= fold.end || fold.end > INT64_MAX) return false;
            previous = fold.line; view.folds.push_back(fold);
        }
    }
    if (!(in >> state.modified >> state.hasSyntax)) return false;
    if (!state.hasSyntax) return state.views[0].folds.empty() && state.views[1].folds.empty();
    auto &syntax = state.syntax;
    if (!(in >> std::quoted(syntax.lexer) >> syntax.tabWidth) || syntax.lexer.empty() || syntax.lexer.size() > 128 ||
        syntax.lexer.find('\0') != std::string::npos || syntax.tabWidth < 1 || syntax.tabWidth > 256) return false;
    for (auto &words : syntax.keywords)
        if (!(in >> std::quoted(words)) || words.size() > ResourceLimits::mib(limits.themeMiB) ||
            words.find('\0') != std::string::npos) return false;
    size_t properties = 0;
    if (!(in >> properties) || properties > ResourceLimits::mib(limits.sessionMetadataMiB)/sizeof(std::pair<std::string,std::string>)) return false;
    syntax.properties.clear();
    for (size_t n = 0;n < properties;++n) {
        std::string key,value;
        if (!(in >> std::quoted(key) >> std::quoted(value)) || key.size() > 256 ||
            value.size() > ResourceLimits::mib(limits.themeMiB) ||
            key.find('\0') != std::string::npos || value.find('\0') != std::string::npos) return false;
        syntax.properties.emplace_back(std::move(key),std::move(value));
    }
    std::vector<CustomLanguage> custom;
    if (!readCustomLanguages(in,custom,limits) || custom.size() > 1) return false;
    if (!custom.empty()) syntax.custom = std::make_shared<CustomLanguage>(std::move(custom[0]));
    return true;
}
}
bool App::acquireStateLock() {
    if (host_.stateDirectory().empty())
        return false;
    const auto directory = fs::u8path(host_.stateDirectory());
    std::error_code ec;
    fs::create_directories(directory, ec);
    if (ec)
        return false;
#ifdef _WIN32
    HANDLE lock = CreateFileW((directory / "session.lock").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (lock == INVALID_HANDLE_VALUE)
        return false;
    stateLock_ = reinterpret_cast<intptr_t>(lock);
#else
    int lock = open((directory / "session.lock").c_str(), O_CREAT | O_RDWR, 0600);
    if (lock < 0)
        return false;
    if (flock(lock, LOCK_EX | LOCK_NB) != 0) {
        close(lock);
        return false;
    }
    stateLock_ = lock;
#endif
    return true;
}
App::~App() {
    folderTask_.reset();
    if (stateLock_ == -1)
        return;
#ifdef _WIN32
    CloseHandle(reinterpret_cast<HANDLE>(stateLock_));
#else
    close(static_cast<int>(stateLock_));
#endif
}
std::string App::documentText(int doc) {
    auto length = sendTo(doc, SCI_GETLENGTH);
    std::string text(static_cast<size_t>(length + 1), '\0');
    sendTo(doc, SCI_GETTEXT, length + 1, reinterpret_cast<intptr_t>(text.data()));
    text.resize(static_cast<size_t>(length));
    return text;
}
bool App::writeState(const std::string &path, bool snapshot, bool portable) {
    if (path.empty())
        return false;
    std::set<int> fromDisk;
    if (snapshot) {
        uint64_t total = 0;
        for (const auto &doc : docs_) {
            if (doc.transient) continue;
            const auto length = static_cast<uint64_t>(sendTo(doc.id,SCI_GETLENGTH));
            // An automatic checkpoint can refer back to a verified, clean
            // large file. Portable archives must always contain its bytes.
            std::error_code ec;
            if (!portable && (length > ordinaryOpenLimit() || doc.diskSize > ordinaryOpenLimit()) &&
                !doc.path.empty() && !doc.absentPlaceholder && !doc.modified && !sendTo(doc.id,SCI_GETMODIFY) &&
                doc.diskKnown && doc.savedDiskHashKnown && !doc.diskChanged && doc.encoding == doc.savedEncoding &&
                fs::is_regular_file(fs::u8path(doc.path),ec) && !diskChanged(doc) && !diskContentChanged(doc)) {
                fromDisk.insert(doc.id);
                continue;
            }
            if (length > ResourceLimits::mib(settings_.resources.sessionMetadataMiB)-total)
                return false;
            total += length;
        }
    }
    std::ostringstream out;
    out << (fromDisk.empty() ? "NotepadSharpSession9\n" : "NotepadSharpSession10\n")
        << fontSize_ << ' ' << fontWeight_ << ' ' << fontItalic_ << ' ' << zoom_ << ' ' << wrap_ << ' '
        << lineNumbers_ << ' ' << whitespace_ << ' ' << eolVisible_ << '\n';
    std::vector<const Doc *> saved;
    for (const auto &doc : docs_)
        if (!doc.transient && (snapshot || !doc.path.empty()))
            saved.push_back(&doc);
    size_t selected = 0;
    for (size_t i = 0; i < saved.size(); ++i)
        if (active() && active()->id == saved[i]->id)
            selected = i;
    out << snapshot << ' ' << saved.size() << ' ' << selected << '\n';
    for (const auto *doc : saved) {
        const bool byPath = fromDisk.count(doc->id) != 0;
        std::error_code ec;
        const auto source = byPath ? fs::absolute(fs::u8path(doc->path),ec).u8string() : doc->path;
        if (ec || source.size() > 32768) return false;
        const bool modified = doc->modified || (snapshot && !portable && !doc->absentPlaceholder &&
                                                 sendTo(doc->id,SCI_GETMODIFY));
        out << std::quoted(source) << ' ' << std::quoted(doc->encoding) << ' ' << modified << ' '
            << sendTo(doc->id, SCI_GETCURRENTPOS) << ' ' << sendTo(doc->id, SCI_GETEOLMODE) << ' '
            << doc->language << ' ' << std::quoted(doc->customLanguage) << ' '
            << doc->userReadOnly << ' '
            << doc->pinned << ' ' << doc->tabColor << ' '
            << std::quoted(snapshot && !byPath ? documentText(doc->id) : std::string()) << ' ' << doc->originalCharset << ' '
            << std::quoted(doc->bufferName) << ' ' << doc->tabRenamed;
        if (!fromDisk.empty()) out << ' ' << byPath;
        out << '\n';
    }
    out << "AutoComplete " << autoComplete_ << '\n';
    out << "RecentFiles " << recentFiles_.size() << '\n';
    for (const auto &path : recentFiles_)
        out << std::quoted(path) << '\n';
    std::vector<PagedSession> paged;
    std::string error;
    if (portable) {
        if (!host_.capturePagedArchive(paged,error)) {
            if (!error.empty()) host_.alert(error);
            return false;
        }
    } else paged = host_.pagedSessions(snapshot);
    if (paged.size() > ResourceLimits::mib(settings_.resources.sessionMetadataMiB)/sizeof(PagedSession)) return false;
    out << "PagedViews11 " << paged.size() << '\n';
    for (const auto &state : paged) {
        out << std::quoted(state.path) << ' ' << std::quoted(snapshot && !portable ? state.recovery : std::string()) << ' '
            << std::quoted(state.encoding) << ' ' << state.dual << ' ' << state.horizontal << ' ' << state.secondary
            << ' ' << state.originalCharset << ' ' << std::quoted(state.bufferName) << ' ' << state.tabRenamed << '\n';
        for (const auto &view : state.views)
            out << view.begin << ' ' << view.anchor << ' ' << view.caret << ' ' << view.firstLine << ' '
                << view.xOffset << ' ' << view.hex << '\n';
        out << state.bookmarks.ranges().size() << '\n';
        for (const auto &range : state.bookmarks.ranges()) out << range.first << ' ' << range.last << '\n';
        if (!writePagedDetails(out,state,settings_.resources)) return false;
        out << state.tabIndex << ' ' << state.selected << ' ' << state.map << ' ' << state.syncScroll << ' ' << state.following << '\n';
        out << state.pinned << ' ' << state.tabColor << ' ' << state.readOnly << ' ' << state.autoComplete << '\n';
        for (const auto &view : state.views) {
            out << view.hidden.size() << '\n';
            for (const auto &range : view.hidden) out << range.begin << ' ' << range.end << '\n';
        }
        writeTabPlacement(out,state.tabs); out << '\n';
        writeViewSync(out,state.synchronization); out << '\n';
        out << state.views[0].direction << ' ' << state.views[1].direction << '\n';
        if (out.tellp() > static_cast<std::streamoff>(ResourceLimits::mib(settings_.resources.sessionMetadataMiB))) return false;
    }
    out << "OrdinaryViews1 " << saved.size() << '\n';
    if (!writeCustomLanguages(out,customLanguages_,settings_.resources)) return false;
    for (const auto *doc : saved) {
        const auto state = host_.sessionViews(doc->id);
        if (!writeSessionViews(out,state) ||
            out.tellp() > static_cast<std::streamoff>(ResourceLimits::mib(settings_.resources.sessionMetadataMiB))) return false;
    }
    if (std::any_of(saved.begin(),saved.end(),[](const auto *doc) { return doc->absentPlaceholder; })) {
        out << "AbsentDocuments1 " << saved.size() << '\n';
        for (const auto *doc : saved) out << doc->absentPlaceholder << '\n';
    }
    const auto contents = out.str();
    if (contents.size() > ResourceLimits::mib(settings_.resources.sessionMetadataMiB))
        return false;
    if (portable) return host_.sessionIO("保存完整会话",[&](DiskDocument::Progress &progress,std::string &failure) {
        return SessionArchive::write(path,contents,paged,settings_.resources,progress,failure);
    },error);
    auto target = fs::u8path(path);
    std::error_code ec;
    if (!target.parent_path().empty())
        fs::create_directories(target.parent_path(), ec);
    return !ec && writeFileAtomic(path,contents,error);
}
bool App::readState(const std::string &path, bool confirm) {
    std::error_code ec;
    fs::file_size(fs::u8path(path), ec);
    if (ec)
        return false;
    std::ifstream probe(fs::u8path(path), std::ios::binary);
    std::string magic;
    // Bound the probe even when an arbitrary binary file is chosen.
    for (char c; magic.size() < 64 && probe.get(c) && c != '\n';) magic += c;
    probe.close();
    const bool portable = magic == SessionArchive::Magic;
    SessionArchive::Loaded archive;
    std::string contents,error;
    if (portable) {
        const auto cache = host_.folderSnapshotDirectory();
        if (!host_.sessionIO("校验并恢复完整会话",[&](DiskDocument::Progress &progress,std::string &failure) {
            return SessionArchive::read(path,cache,archive,settings_.resources,progress,failure);
        },error)) return false;
        contents = std::move(archive.metadata);
    } else if (!readFileBounded(path,static_cast<size_t>(ResourceLimits::mib(settings_.resources.sessionMetadataMiB)),contents,error))
        return false;
    if (contents.find('<') != std::string::npos && magic.rfind("NotepadSharp",0) != 0) {
        const bool imported = importNppSession(path,confirm,error);
        if (!imported && !error.empty()) host_.alert(error);
        return imported;
    }
    std::istringstream in(contents);
    std::getline(in,magic);
    if (magic != "NotepadSharpSession2" && magic != "NotepadSharpSession3" && magic != "NotepadSharpSession4" &&
        magic != "NotepadSharpSession5" && magic != "NotepadSharpSession6" && magic != "NotepadSharpSession7" &&
        magic != "NotepadSharpSession8" && magic != "NotepadSharpSession9" && magic != "NotepadSharpSession10")
        return false;
    const int sessionVersion = magic == "NotepadSharpSession10" ? 10 : magic.back()-'0';
    int fontSize, weight, zoom;
    bool italic, wrap, numbers, whitespace, eolVisible, snapshot;
    size_t count, selected;
    if (!(in >> fontSize >> weight >> italic >> zoom >> wrap >> numbers >> whitespace >> eolVisible >>
          snapshot >> count >> selected) ||
        count > contents.size()/20 || fontSize < 6 || fontSize > 72 || weight < 100 || weight > 800 || zoom < -10 ||
        zoom > 100 || (count ? selected >= count : selected != 0) || (sessionVersion == 10 && (!snapshot || portable)))
        return false;
    struct Saved {
        std::string path, encoding, text, bufferName;
        bool tabRenamed = false;
        bool modified, originalCharset = false;
        intptr_t pos;
        int eol;
        int language = -1;
        std::string customLanguage;
        bool readOnly = false;
        bool pinned = false;
        int tabColor = -1;
        SessionViews views;
        bool absentPlaceholder = false, restoreAbsent = false, selected = false, byPath = false;
    };
    std::vector<Saved> saved;
    const auto metadataBudget = ResourceLimits::mib(settings_.resources.sessionMetadataMiB);
    if (count > metadataBudget/sizeof(Saved)) return false;
    for (size_t i = 0; i < count; ++i) {
        Saved item;
        item.selected = i == selected;
        if (!(in >> std::quoted(item.path) >> std::quoted(item.encoding) >> item.modified >> item.pos >>
              item.eol))
            return false;
        if (magic != "NotepadSharpSession2" && !(in >> item.language))
            return false;
        if (sessionVersion >= 4 &&
            (!(in >> std::quoted(item.customLanguage)) || item.customLanguage.size() > metadataBudget ||
             item.customLanguage.find_first_of("\r\n\0",0,3) != std::string::npos))
            return false;
        if (magic != "NotepadSharpSession2" && !(in >> item.readOnly))
            return false;
        if (sessionVersion >= 5 && (!(in >> item.pinned >> item.tabColor) || !TabColours::valid(item.tabColor)))
            return false;
        if (!(in >> std::quoted(item.text)) || item.language < -1 || item.language >= languageChoiceCount)
            return false;
        if (sessionVersion >= 8 && !(in >> item.originalCharset)) return false;
        if (sessionVersion >= 9 && (!(in >> std::quoted(item.bufferName) >> item.tabRenamed) ||
            (item.path.empty() ? !validDocumentName(item.bufferName,32768) :
                !item.bufferName.empty() || item.tabRenamed))) return false;
        if (item.eol < 0 || item.eol > 2 || item.pos < 0 || !TextEncoding::supported(item.encoding) ||
            item.path.size() > 32768 || item.path.find('\0') != std::string::npos)
            return false;
        if (sessionVersion == 10) {
            std::string marker;
            if (!(in >> marker) || (marker != "0" && marker != "1")) return false;
            item.byPath = marker == "1";
            if (item.byPath && (item.modified || !item.text.empty() || !fs::u8path(item.path).is_absolute())) return false;
        }
        std::string checked, error;
        if (snapshot && !TextEncoding::encodeEditorText(item.text, "UTF-8", checked, error))
            return false;
        saved.push_back(std::move(item));
    }
    std::set<std::u32string> bufferIdentities;
    if (sessionVersion >= 9) {
        for (const auto &item : saved)
            if (!bufferIdentities.insert(documentNameKey(item.path.empty() ? item.bufferName : item.path)).second) return false;
    }
    bool complete = true;
    std::string feature;
    if (in >> feature) {
        if (feature != "AutoComplete" || !(in >> complete))
            return false;
    }
    std::vector<std::string> recent;
    bool hasRecent = false;
    if (in >> feature) {
        size_t count = 0;
        if (feature != "RecentFiles" || !(in >> count) || count > recentFileMaximum)
            return false;
        hasRecent = true;
        for (size_t i = 0; i < count; ++i) {
            std::string path;
            if (!(in >> std::quoted(path)) || path.size() > 32768 || path.find('\0') != std::string::npos)
                return false;
            recent.push_back(std::move(path));
        }
    }
    std::vector<PagedSession> paged;
    std::set<int> tabIndices;
    bool selectedPaged = false;
    if (in >> feature) {
        size_t count = 0;
        if ((feature != "PagedViews1" && feature != "PagedViews2" && feature != "PagedViews3" && feature != "PagedViews4" && feature != "PagedViews5" && feature != "PagedViews6" && feature != "PagedViews7" && feature != "PagedViews8" && feature != "PagedViews9" && feature != "PagedViews10" && feature != "PagedViews11") || !(in >> count) ||
            count > contents.size()/24 || count > (metadataBudget-saved.size()*sizeof(Saved))/sizeof(PagedSession)) return false;
        const int pagedVersion = feature == "PagedViews11" ? 11 : feature == "PagedViews10" ? 10 : feature.back()-'0';
        const bool names = pagedVersion >= 10,charset = pagedVersion >= 9;
        const bool synchronization = pagedVersion >= 8,groups = pagedVersion >= 7;
        const bool metadata = pagedVersion >= 6,tabs = pagedVersion >= 5;
        const bool shape = pagedVersion >= 4,details = pagedVersion >= 3,hasBookmarks = pagedVersion >= 2;
        for (size_t i = 0; i < count; ++i) {
            PagedSession state;
            state.bookmarks.setRangeLimit(settings_.resources.bookmarkRanges);
            if (!(in >> std::quoted(state.path) >> std::quoted(state.recovery) >> std::quoted(state.encoding) >>
                  state.dual >> state.horizontal >> state.secondary) || (!names && state.path.empty()) || state.path.size() > 32768 ||
                state.recovery.size() > 32768 || state.path.find('\0') != std::string::npos ||
                state.recovery.find('\0') != std::string::npos ||
                !TextEncoding::supported(state.encoding) || (!state.dual && state.secondary))
                return false;
            if (charset && !(in >> state.originalCharset)) return false;
            if (names && (!(in >> std::quoted(state.bufferName) >> state.tabRenamed) ||
                (state.path.empty() ? !validDocumentName(state.bufferName,32768) :
                    !state.bufferName.empty() || state.tabRenamed) ||
                !bufferIdentities.insert(documentNameKey(state.path.empty() ? state.bufferName : state.path)).second))
                return false;
            for (auto &view : state.views) {
                if (!(in >> view.begin >> view.anchor >> view.caret >> view.firstLine >> view.xOffset >> view.hex) ||
                    view.begin > INT64_MAX || view.anchor > INT64_MAX || view.caret > INT64_MAX ||
                    view.firstLine < 0 || view.xOffset < 0) return false;
            }
            if (hasBookmarks) {
                size_t ranges = 0; uint64_t previous = 0;
                if (!(in >> ranges) || ranges > size_t(settings_.resources.bookmarkRanges)) return false;
                for (size_t j = 0;j < ranges;++j) {
                    uint64_t first = 0,last = 0;
                    if (!(in >> first >> last) || first <= previous || last < first || last > INT64_MAX ||
                        !state.bookmarks.add(first,last)) return false;
                    previous = last;
                }
            }
            if (details && !readPagedDetails(in,state,settings_.resources,shape,pagedVersion >= 11)) return false;
            if (state.path.empty() && (!snapshot || !state.modified)) return false;
            if (tabs) {
                if (!(in >> state.tabIndex >> state.selected >> state.map >> state.syncScroll >> state.following) ||
                    state.tabIndex < -1 || (state.tabIndex >= 0 && size_t(state.tabIndex) >= saved.size()+count)) return false;
                if ((state.tabIndex >= 0 && !tabIndices.insert(state.tabIndex).second) ||
                    (state.selected && selectedPaged)) return false;
                selectedPaged |= state.selected;
            }
            if (metadata && (!(in >> state.pinned >> state.tabColor >> state.readOnly >> state.autoComplete) ||
                !TabColours::valid(state.tabColor))) return false;
            if (metadata) for (auto &view : state.views) {
                size_t hidden = 0;
                if (!(in >> hidden) || hidden > size_t(settings_.resources.syntaxFolds) || (view.hex && hidden)) return false;
                uint64_t previousEnd = 0;
                for (size_t n = 0;n < hidden;++n) {
                    DiskDocument::Match range;
                    if (!(in >> range.begin >> range.end) || range.begin >= range.end ||
                        range.end > INT64_MAX || (n && range.begin <= previousEnd)) return false;
                    previousEnd = range.end; view.hidden.push_back(range);
                }
            }
            if (!state.hasSyntax && (!state.views[0].hidden.empty() || !state.views[1].hidden.empty())) return false;
            if (groups && !readTabPlacement(in,state.tabs)) return false;
            state.synchronization.vertical = state.synchronization.horizontal = state.syncScroll;
            if (synchronization) {
                if (!readViewSync(in,state.synchronization)) return false;
                for (auto &view : state.views)
                    if (!(in >> view.direction) || view.direction < SC_BIDIRECTIONAL_DISABLED ||
                        view.direction > SC_BIDIRECTIONAL_R2L) return false;
            }
            paged.push_back(std::move(state));
        }
    }
    std::vector<CustomLanguage> sessionLanguages;
    const bool ordinaryDetails = sessionVersion >= 7;
    if (ordinaryDetails) {
        size_t count = 0;
        if (!(in >> feature >> count) || feature != "OrdinaryViews1" || count != saved.size() ||
            !readCustomLanguages(in,sessionLanguages,settings_.resources)) return false;
        for (auto &item : saved) {
            intptr_t lines = INTPTR_MAX;
            if (snapshot && !item.byPath) {
                lines = 1;
                for (size_t n = 0;n < item.text.size();++n)
                    if (item.text[n] == '\r') { ++lines; if (n+1 < item.text.size() && item.text[n+1] == '\n') ++n; }
                    else if (item.text[n] == '\n') ++lines;
            }
            if (!readSessionViews(in,item.views,settings_.resources,
                snapshot && !item.byPath ? static_cast<intptr_t>(item.text.size()) : INTPTR_MAX,lines) ||
                (!item.customLanguage.empty() && item.customLanguage != customLanguageTemplateKey &&
                 !customLanguageFor(sessionLanguages,item.path,item.customLanguage))) return false;
        }
    }
    if (in >> feature) {
        size_t entries = 0;
        if (feature != "AbsentDocuments1" || !(in >> entries) || entries != saved.size()) return false;
        for (auto &item : saved)
            if (!(in >> item.absentPlaceholder) || (item.absentPlaceholder &&
                (item.path.empty() || item.modified || !item.text.empty() || item.byPath))) return false;
        if (in >> feature) return false;
    }
    if (portable) {
        if (!snapshot || paged.size() != archive.documents.size()) return false;
        for (size_t n = 0;n < paged.size();++n) {
            auto &state = paged[n]; const auto &doc = *archive.documents[n];
            if (!state.recovery.empty() || state.path != doc.path() || state.encoding != doc.encoding() ||
                state.modified != doc.modified() || state.originalCharset != doc.originalCharset()) return false;
            for (const auto &view : state.views) {
                if (view.begin > doc.size() || view.anchor > doc.size() || view.caret > doc.size()) return false;
                for (const auto &range : view.selections.ranges)
                    if (range.anchor > doc.size() || range.caret > doc.size()) return false;
                if (view.selections.rectangular() &&
                    (view.selections.rectangle.anchor > doc.size() || view.selections.rectangle.caret > doc.size())) return false;
            }
            state.recovery = doc.manifest();
        }
        if (!host_.sessionIO("准备会话语法与折叠",[&](DiskDocument::Progress &progress,std::string &failure) {
            for (size_t n = 0;n < paged.size();++n) {
                auto &state = paged[n];
                if (!state.hasSyntax) continue;
                auto source = StreamArtifacts::PrintSnapshot::create(*archive.documents[n],false,progress,failure);
                if (!source) return false;
                const auto &limits = settings_.resources;
                state.preparedSyntax = DiskSyntax::create(source,state.syntax,
                    {ResourceLimits::mib(limits.syntaxDiskMiB),uint64_t(limits.syntaxLines),
                         static_cast<size_t>(ResourceLimits::kib(limits.syntaxTokenKiB)),
                         {static_cast<size_t>(limits.udlNesting),static_cast<size_t>(limits.udlStates)}},progress,failure);
                if (!state.preparedSyntax) return false;
                for (const auto &view : state.views) for (const auto &fold : view.folds) {
                    uint64_t begin = 0,end = 0;
                    if (!state.preparedSyntax->foldRange(fold.line,begin,end,failure,&progress) ||
                        begin != fold.begin || end != fold.end) return false;
                }
                for (const auto &view : state.views) for (const auto &range : view.hidden) {
                    uint64_t first = 0,last = 0,begin = 0,end = 0; int level = 0;
                    if (range.end > source->size() ||
                        !state.preparedSyntax->lineFromPosition(range.begin,first,failure) || !first ||
                        !state.preparedSyntax->line(first,begin,end,level,failure) || begin != range.begin ||
                        !state.preparedSyntax->lineFromPosition(range.end,last,failure) ||
                        !state.preparedSyntax->line(last,begin,end,level,failure) ||
                        (begin != range.end && range.end != source->size())) return false;
                }
            }
            return !progress.cancel;
        },error)) return false;
    }
    for (auto &state : paged) if (state.hasSyntax && state.syntax.custom) {
        bool automatic = false,draft = false;
        for (const auto &[key,value] : state.syntax.properties) {
            if (key == "notepadsharp.language.automatic") automatic = value == "1";
            if (key == "notepadsharp.udl.template") draft = value == "1";
        }
        const auto identity = state.path.empty() ? state.bufferName : state.path;
        const auto *installed = customLanguageFor(customLanguages_,identity,state.syntax.custom->name);
        if (!draft && !installed && (confirm || (customLanguageSources_.empty() && !customLanguageLoadFailed_))) continue;
        auto current = syntaxForPath(identity,-1,draft ? customLanguageTemplateKey :
            automatic ? std::string() : installed ? installed->name : std::string());
        std::ostringstream oldRules,newRules;
        writeCustomLanguages(oldRules,{*state.syntax.custom},settings_.resources);
        writeCustomLanguages(newRules,current.custom ? std::vector<CustomLanguage>{*current.custom} : std::vector<CustomLanguage>{},settings_.resources);
        if (oldRules.str() != newRules.str()) {
            state.preparedSyntax.reset();
            for (auto &view : state.views) view.folds.clear();
        }
        state.syntax = std::move(current);
    }
    // Installed XML definitions remain authoritative. Manual portable sessions can
    // contribute missing definitions, but stale automatic recovery cannot resurrect removals.
    auto mergedLanguages = customLanguages_;
    if (ordinaryDetails && (confirm || (customLanguageSources_.empty() && !customLanguageLoadFailed_))) {
        for (auto &language : sessionLanguages)
            if (!customLanguageFor(mergedLanguages,{},language.name)) mergedLanguages.push_back(std::move(language));
        if (!validateCustomLanguages(mergedLanguages,settings_.resources)) return false;
    }
    for (auto &item : saved) {
        ec.clear();
        item.restoreAbsent = !item.path.empty() && (!snapshot || item.absentPlaceholder || item.byPath) &&
            !fs::is_regular_file(fs::u8path(item.path),ec);
    }
    // An absent paged source without a usable recovery has no bytes to page.
    // Restore its tab/view placement through an ordinary empty document instead.
    for (auto it = paged.begin();it != paged.end();) {
        ec.clear();
        const bool recovery = !it->recovery.empty() && fs::is_regular_file(fs::u8path(it->recovery),ec);
        ec.clear();
        if (portable || recovery || fs::is_regular_file(fs::u8path(it->path),ec)) { ++it; continue; }
        Saved item; item.path = it->path; item.encoding = it->encoding; item.modified = false;
        item.pos = 0; item.eol = settings_.defaultEol < 0 ? host_.defaultEol() : settings_.defaultEol;
        item.readOnly = it->readOnly; item.pinned = it->pinned; item.tabColor = it->tabColor;
        item.restoreAbsent = item.absentPlaceholder = true; item.selected = it->selected;
        item.views.dual = it->dual; item.views.horizontal = it->horizontal; item.views.secondary = it->secondary;
        item.views.map = it->map; item.views.sync = it->syncScroll; item.views.synchronization = it->synchronization;
        item.views.tabs = it->tabs;
        if (!item.views.tabs.present && it->tabIndex >= 0) {
            item.views.tabs.present = true; item.views.tabs.index = it->tabIndex;
            item.views.tabs.selected[0] = it->selected;
        }
        for (size_t n = 0;n < item.views.views.size();++n) {
            item.views.views[n].zoom = it->views[n].zoom;
            item.views.views[n].direction = it->views[n].direction;
        }
        item.views = absentSessionViews(std::move(item.views));
        if (it->hasSyntax) {
            if (it->syntax.custom) item.customLanguage = it->syntax.custom->name;
            const auto identity = syntaxThemeLanguage(it->syntax.properties,it->syntax.lexer);
            item.language = languageChoiceForIdentity(identity);
            for (const auto &[key,value] : it->syntax.properties)
                if (key == "notepadsharp.language.automatic" && value == "1") item.language = -1;
        }
        saved.push_back(std::move(item)); it = paged.erase(it);
    }
    const bool keepAbsent = settings_.keepSessionAbsentFileEntries &&
        std::any_of(saved.begin(),saved.end(),[](const auto &item) { return item.restoreAbsent; }) &&
        host_.askKeepAbsentSessionFiles(path,confirm);
    // Parse and verify every payload before asking to close existing work.
    if (confirm) {
        if (!host_.prepareSessionReplacement()) return true;
        if (!onCloseRequested()) { host_.cancelSessionReplacement(); return true; }
        host_.finishSessionReplacement(paged);
    }
    restoring_ = true;
    auto old = std::move(docs_);
    docs_.clear();
    active_ = -1;
    for (const auto &doc : old)
        host_.destroyEditor(doc.id);
    autoComplete_ = complete;
    if (ordinaryDetails) { customLanguages_ = std::move(mergedLanguages); ++customLanguageRevision_; }
    fontSize_ = fontSize;
    fontWeight_ = weight;
    fontItalic_ = italic;
    zoom_ = zoom;
    wrap_ = wrap;
    lineNumbers_ = numbers;
    whitespace_ = whitespace;
    eolVisible_ = eolVisible;
    int selectedId = 0;
    for (size_t i = 0; i < saved.size(); ++i) {
        const auto &item = saved[i];
        if (item.restoreAbsent && !keepAbsent) continue;
        if (item.restoreAbsent || (snapshot && !item.absentPlaceholder && !item.byPath)) {
            onCommand(CmdNew);
            auto *doc = active();
            send(SCI_SETREADONLY,0);
            doc->path = item.path;
            if (item.path.empty() && !item.bufferName.empty()) doc->bufferName = item.bufferName;
            else if (!item.path.empty()) doc->bufferName.clear();
            doc->tabRenamed = item.tabRenamed;
            doc->encoding = item.encoding;
            doc->savedEncoding = item.encoding;
            doc->absentPlaceholder = item.restoreAbsent;
            const std::string empty;
            const auto &text = item.restoreAbsent ? empty : item.text;
            const bool modified = !item.restoreAbsent && item.modified;
            const auto collectingUndo = send(SCI_GETUNDOCOLLECTION);
            if (!modified) send(SCI_SETUNDOCOLLECTION,0);
            send(SCI_SETSTATUS,SC_STATUS_OK);
            send(SCI_ADDTEXT, text.size(), reinterpret_cast<intptr_t>(text.data()));
            const bool loaded = send(SCI_GETSTATUS) == SC_STATUS_OK && send(SCI_GETLENGTH) == intptr_t(text.size());
            send(SCI_SETUNDOCOLLECTION,collectingUndo);
            if (!loaded) {
                // Never let a partial buffer overwrite a file or its recovery snapshot.
                send(SCI_SETSTATUS,SC_STATUS_OK);
                send(SCI_CLEARALL);
                send(SCI_EMPTYUNDOBUFFER);
                send(SCI_SETSAVEPOINT);
                doc->path.clear();
                doc->bufferName = nextUntitledName();
                doc->tabRenamed = doc->modified = doc->absentPlaceholder = false;
                applyReadOnly(*doc);
                if (!confirm) suppressSession_ = true;
                host_.alert("编辑器未能完整恢复文档，原会话文件已保留。请另存其他修改后重新打开会话。");
                continue;
            }
            send(SCI_EMPTYUNDOBUFFER);
            if (!modified)
                send(SCI_SETSAVEPOINT);
            doc->modified = modified;
            applyLexer(*doc);
            applyView(doc->id);
            send(SCI_SETEOLMODE, item.eol);
        } else {
            if (item.path.empty() || !fs::is_regular_file(fs::u8path(item.path), ec))
                continue;
            openPath(item.path,false);
            if (!active() || active()->path != item.path) continue;
            if(active()&&active()->path==item.path&&active()->encoding!=item.encoding)
                reloadEncoded(item.encoding);
        }
        if (active()) {
            active()->originalCharset = item.originalCharset &&
                TextEncoding::codecName(active()->encoding).compare(0,4,"UTF-") != 0;
            active()->pinned = item.pinned; active()->tabColor = item.tabColor;
            observeDisk(*active());
            if (snapshot && !item.absentPlaceholder && !item.byPath && !active()->path.empty())
                active()->diskChanged = true;
            active()->language = item.language;
            active()->customLanguage = item.customLanguage == customLanguageTemplateKey ||
                customLanguageFor(customLanguages_,documentIdentity(*active()),item.customLanguage) ? item.customLanguage : std::string();
            applyLexer(*active());
            applyView(active()->id);
            setUserReadOnly(active()->id,item.readOnly || globalReadOnly_);
            send(SCI_GOTOPOS, std::min<intptr_t>(item.pos, send(SCI_GETLENGTH)));
            if (ordinaryDetails || item.restoreAbsent)
                host_.restoreSessionViews(active()->id,item.restoreAbsent ? absentSessionViews(item.views) : item.views);
            if (item.selected)
                selectedId = active()->id;
        }
    }
    if (docs_.empty() && paged.empty())
        onCommand(CmdNew);
    if (selectedId)
        onTabChanged(selectedId);
    if (hasRecent) {
        if (settings_.checkHistoryFiles) recent.erase(std::remove_if(recent.begin(),recent.end(),[](const auto &path) {
            std::error_code ec; return !fs::is_regular_file(fs::u8path(path),ec);
        }),recent.end());
        if (recent.size() > size_t(settings_.recentFileCount)) recent.resize(settings_.recentFileCount);
        recentFiles_ = std::move(recent);
    }
    if (portable) archive.release();
    host_.restorePagedSessions(paged);
    restoring_ = false;
    touchTitles();
    return true;
}
void App::checkpoint() {
    if (restoring_ || stateLock_ == -1 || host_.stateDirectory().empty())
        return;
    std::string error;
    const bool snapshot = suppressSession_ || !settings_.snapshotMode ||
        writeState((fs::u8path(host_.stateDirectory()) / "recovery.nss").u8string(), true);
    const bool versions = checkpointVersions(error);
    const bool success = snapshot && versions;
    if (!success && !checkpointFailed_)
        host_.alert(snapshot ? "历史版本写入失败，请检查配置目录和资源限额。\n"+error :
            "自动恢复快照未更新。请及时保存草稿，检查配置目录是否可写，或调高会话元数据与普通快照限额（当前 "+
            std::to_string(settings_.resources.sessionMetadataMiB)+" MiB）。\n"+error);
    checkpointFailed_ = !success;
}
void App::persistCleanState() {
    if (restoring_ || stateLock_ == -1 || host_.stateDirectory().empty())
        return;
    const auto directory = fs::u8path(host_.stateDirectory());
    if (!saveSettings((directory / "settings.nsp").u8string(), settings()))
        host_.alert("设置写入失败。");
    if (suppressSession_) return;
    if (writeState((directory / "session.nss").u8string(), false)) {
        std::error_code ec;
        fs::remove(directory / "recovery.nss", ec);
    }
}

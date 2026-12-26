#include "App.h"
#include "Scintilla.h"
#include "TextEncoding.h"
#include "FileReadOnly.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
namespace fs = std::filesystem;
void App::applyReadOnly(Doc &doc) {
    sendTo(doc.id,SCI_SETREADONLY,doc.userReadOnly || doc.fileReadOnly || doc.absentPlaceholder || doc.monitoring || savingForbidden_);
}
void App::refreshFileReadOnly(Doc &doc) {
    bool value = false; std::string error;
    if (::fileReadOnly(doc.path,value,error) && value != doc.fileReadOnly) {
        doc.fileReadOnly = value; applyReadOnly(doc);
    }
}
void App::setUserReadOnly(int id,bool enabled) {
    auto *doc = findDoc(id);
    if (!doc || doc->transient || (!enabled && savingForbidden_)) return;
    doc->userReadOnly = enabled; applyReadOnly(*doc); updateStatus();
}
bool App::userReadOnly(int id) const {
    for (const auto &doc : docs_) if (doc.id == id) return doc.userReadOnly;
    return false;
}
bool App::systemReadOnly(int id) const {
    for (const auto &doc : docs_) if (doc.id == id) return doc.fileReadOnly || doc.absentPlaceholder;
    return false;
}
uint64_t App::diskHash(const std::string &bytes) {
    uint64_t value = UINT64_C(14695981039346656037);
    for (unsigned char byte : bytes) { value ^= byte; value *= UINT64_C(1099511628211); }
    return value;
}
namespace {
bool hashFile(const std::string &path,uint64_t &value) {
    std::ifstream in(fs::u8path(path),std::ios::binary);
    if (!in) return false;
    value = UINT64_C(14695981039346656037);
    char buffer[65536];
    while (in) {
        in.read(buffer,sizeof buffer);
        for (std::streamsize i = 0; i < in.gcount(); ++i) {
            value ^= static_cast<unsigned char>(buffer[i]); value *= UINT64_C(1099511628211);
        }
    }
    return in.eof() && !in.bad();
}
}
void App::refreshDiskHash(Doc &doc) {
    std::string bytes, error;
    uint64_t current = 0;
    if (!TextEncoding::encodeEditorText(documentText(doc.id),doc.savedEncoding,bytes,error) || !hashFile(doc.path,current)) {
        doc.savedDiskHashKnown = false; doc.diskChanged = true; return;
    }
    doc.savedDiskHash = diskHash(bytes); doc.savedDiskHashKnown = true;
    if (doc.savedDiskHash != current) doc.diskChanged = true;
}
bool App::diskContentChanged(const Doc &doc) const {
    if (!doc.savedDiskHashKnown) return false;
    uint64_t hash = 0;
    return !hashFile(doc.path,hash) || hash != doc.savedDiskHash;
}
bool App::monitoring() const {
    return active_ >= 0 && active_ < static_cast<int>(docs_.size()) && docs_[active_].monitoring;
}
std::vector<std::string> App::documentNames() const {
    std::vector<std::string> names;
    for (const auto &doc : docs_)
        names.push_back(displayName(doc) + (doc.path.empty() ? "" : " — " + doc.path));
    return names;
}
void App::rememberFile(const std::string &path) {
    if (restoring_ || path.empty() || !settings_.recentFileCount)
        return;
    std::error_code ec;
    const auto normalized = fs::absolute(fs::u8path(path), ec).lexically_normal().u8string();
    if (ec)
        return;
    recentFiles_.erase(std::remove_if(recentFiles_.begin(), recentFiles_.end(),
                                      [&](const auto &item) {
                                          std::error_code compare;
                                          return item == normalized ||
                                                 fs::equivalent(fs::u8path(item), fs::u8path(normalized),
                                                                compare);
                                      }),
                       recentFiles_.end());
    recentFiles_.insert(recentFiles_.begin(), normalized);
    if (recentFiles_.size() > size_t(settings_.recentFileCount))
        recentFiles_.resize(settings_.recentFileCount);
}
void App::observeDisk(Doc &doc) {
    refreshFileReadOnly(doc);
    if (doc.path.empty())
        return;
    std::error_code ec;
    auto path = fs::u8path(doc.path);
    auto time = fs::last_write_time(path, ec);
    if (ec)
        return;
    auto size = fs::file_size(path, ec);
    if (ec)
        return;
    doc.diskTime = static_cast<int64_t>(time.time_since_epoch().count());
    doc.diskSize = size;
    doc.diskKnown = true;
    doc.diskChanged = false;
}
bool App::diskChanged(const Doc &doc) const {
    if (doc.path.empty())
        return false;
    if (!doc.diskKnown) {
        std::error_code error;
        return (doc.diskChanged || doc.absentPlaceholder) && fs::is_regular_file(fs::u8path(doc.path),error) && !error;
    }
    std::error_code ec;
    auto path = fs::u8path(doc.path);
    auto time = fs::last_write_time(path, ec);
    if (ec)
        return true;
    auto size = fs::file_size(path, ec);
    return ec || size != doc.diskSize ||
           static_cast<int64_t>(time.time_since_epoch().count()) != doc.diskTime;
}
void App::toggleMonitoring() {
    auto *doc = active();
    if (!doc || doc->transient)
        return;
    if (doc->monitoring) {
        doc->monitoring = false;
        doc->follower.reset();
        refreshDiskHash(*doc);
        applyReadOnly(*doc);
        updateStatus();
        return;
    }
    startMonitoring(*doc);
}
void App::enableMonitoringMode() {
    monitoringMode_ = true;
    for (auto &doc : docs_)
        if (!doc.transient && !doc.monitoring && !doc.modified && !doc.path.empty() &&
            !doc.absentPlaceholder && !doc.diskChanged) startMonitoring(doc);
}
void App::startMonitoring(Doc &document) {
    auto *doc = &document;
    if (doc->path.empty() || doc->modified || sendTo(doc->id,SCI_GETMODIFY)) {
        host_.alert("请先保存文档，再启用文件监视。");
        return;
    }
    if (doc->diskChanged || diskChanged(*doc) || diskContentChanged(*doc)) {
        host_.alert("磁盘文件已变化，请先重新载入，再启用监视。");
        return;
    }
    auto follower = std::make_shared<FileFollower>();
    std::string error;
    if (!follower->start(doc->path,doc->encoding,error)) { host_.alert(error); return; }
    doc->follower = std::move(follower);
    doc->monitorReadOnly = doc->userReadOnly;
    doc->monitoring = true;
    sendTo(doc->id,SCI_SETREADONLY, 1);
    sendTo(doc->id,SCI_DOCUMENTEND);
    updateStatus();
}
void App::followFile(Doc &doc) {
    if (!doc.follower) return;
    const auto update = doc.follower->poll();
    if (!update.error.empty()) {
        doc.monitoring = false;
        doc.follower.reset();
        doc.diskChanged = true;
        if (update.missing) doc.diskKnown = false;
        applyReadOnly(doc);
        host_.alert(update.error+"\n文件跟随已停止，已有编辑器内容保留。\n"+doc.path);
        return;
    }
    if (!update.reset && update.text.empty()) {
        observeDisk(doc); doc.diskChanged = update.pending;
        return;
    }
    const auto oldLength = sendTo(doc.id,SCI_GETLENGTH);
    const auto position = sendTo(doc.id,SCI_GETCURRENTPOS);
    const auto anchor = sendTo(doc.id,SCI_GETANCHOR);
    const auto firstLine = sendTo(doc.id,SCI_GETFIRSTVISIBLELINE);
    const bool atEnd = position == oldLength && anchor == position &&
        firstLine + sendTo(doc.id,SCI_LINESONSCREEN) >= sendTo(doc.id,SCI_GETLINECOUNT)-1;
    const auto undo = sendTo(doc.id,SCI_GETUNDOCOLLECTION);
    sendTo(doc.id,SCI_SETREADONLY,0);
    sendTo(doc.id,SCI_SETUNDOCOLLECTION,0);
    if (update.reset) sendTo(doc.id,SCI_CLEARALL);
    sendTo(doc.id,SCI_APPENDTEXT,update.text.size(),reinterpret_cast<intptr_t>(update.text.data()));
    sendTo(doc.id,SCI_SETUNDOCOLLECTION,undo);
    sendTo(doc.id,SCI_EMPTYUNDOBUFFER);
    sendTo(doc.id,SCI_SETSAVEPOINT);
    sendTo(doc.id,SCI_SETREADONLY,1);
    doc.encoding = update.encoding; doc.savedEncoding = update.encoding; doc.modified = false;
    doc.savedDiskHashKnown = false;
    observeDisk(doc);
    doc.diskChanged = update.pending;
    if (atEnd) sendTo(doc.id,SCI_DOCUMENTEND);
    else {
        const auto length = sendTo(doc.id,SCI_GETLENGTH);
        sendTo(doc.id,SCI_SETSEL,std::min<intptr_t>(anchor,length),std::min<intptr_t>(position,length));
        sendTo(doc.id,SCI_SETFIRSTVISIBLELINE,firstLine);
    }
    touchTitles();
}
bool App::approveExternalReload(const std::string &path,bool dirty) {
    if (settings_.fileAutoReload && !dirty) return true;
    for (const auto &doc : docs_) if (doc.path == path) { onTabChanged(doc.id); break; }
    host_.focusSpecialFile(path);
    return host_.askReloadExternal(nativeMessage(settings_,
        dirty ? "DoReloadOrNotAndLooseChange" : "DoReloadOrNot","磁盘文件已变化",
        "\"$STR_REPLACE$\"\n\n磁盘文件已变化。是否重新载入？"+
        std::string(dirty ? "\n当前未保存的修改将被丢弃。" : ""),0,&path),dirty);
}
bool App::approveExternalFileRetention(const std::string &path) {
    for (const auto &doc : docs_) if (doc.path == path) { onTabChanged(doc.id); break; }
    host_.focusSpecialFile(path);
    return host_.askKeepExternalFile(nativeMessage(settings_,"DoCloseOrNot","保留已不存在的文件",
        "文件“$STR_REPLACE$”已不存在。\n是否在编辑器中保留此文件？",0,&path));
}
void App::pollFiles() {
    if (pollingFiles_ || restoring_ || macroRecording())
        return;
    pollingFiles_ = true;
    struct Guard {
        bool &flag;
        ~Guard() { flag = false; }
    } guard{pollingFiles_};
    auto visible = host_.visibleDocumentIDs();
    if (visible.empty() && active()) visible.push_back(active()->id);
    std::vector<int> ids;
    for (const auto &doc : docs_)
        if (!doc.transient && !doc.path.empty())
            ids.push_back(doc.id);
    for (int id : ids) {
        auto *doc = findDoc(id);
        if (doc) refreshFileReadOnly(*doc);
        if (doc && doc->monitoring) { followFile(*doc); continue; }
        if (!settings_.fileDetectionScope || (settings_.fileDetectionScope == 2 &&
            std::find(visible.begin(),visible.end(),id) == visible.end())) continue;
        if (!doc || !diskChanged(*doc))
            continue;
        std::error_code ec;
        const bool exists = fs::is_regular_file(fs::u8path(doc->path), ec) && !ec;
        if (exists && doc->absentPlaceholder) {
            doc->absentPlaceholder = false;
            applyReadOnly(*doc);
        }
        // Remember this version even when the user keeps the buffer; do not prompt every tick.
        observeDisk(*doc);
        doc->diskChanged = true;
        if (!exists) {
            if (!doc->diskKnown)
                continue;
            doc->diskKnown = false;
            doc->deferredReload = false;
            doc->modified = true; touchTitles();
            if (doc->monitoring) {
                doc->monitoring = false;
                applyReadOnly(*doc);
            }
            const auto path = doc->path;
            if (!approveExternalFileRetention(path)) closeDocument(id,false);
            continue;
        }
        const bool dirty = !doc->deferredReload && (doc->modified || sendTo(id,SCI_GETMODIFY));
        const bool reload = approveExternalReload(doc->path,dirty);
        if (reload && findDoc(id)) {
            auto currentViews = host_.visibleDocumentIDs();
            if (currentViews.empty() && active()) currentViews.push_back(active()->id);
            if (std::find(currentViews.begin(),currentViews.end(),id) == currentViews.end()) {
                auto *remaining = findDoc(id);
                remaining->deferredReload = true;
                remaining->modified = remaining->diskChanged = false;
                touchTitles(); continue;
            }
            const bool goEnd = settings_.fileReloadGoEnd &&
                std::find(visible.begin(),visible.end(),id) != visible.end();
            if (!reloadDocument(*findDoc(id),{},true,{},goEnd)) {
                if (auto *remaining = findDoc(id)) remaining->modified = true;
            }
        } else if (auto *remaining = findDoc(id)) {
            remaining->modified = true;
        }
        touchTitles();
    }
    updateStatus();
}

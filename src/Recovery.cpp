#include "App.h"
#include "AtomicFile.h"
#include "BackupPath.h"
#include "TextEncoding.h"
#include "Scintilla.h"
#include "FileReadOnly.h"
#include <chrono>
#include <filesystem>
#include <fstream>
namespace fs = std::filesystem;
namespace {
bool decodeVersion(const HistoryEntry &entry,const std::string &bytes,std::string &text,std::string &error) {
    if (!entry.recovery || entry.raw) return TextEncoding::decodeAs(bytes,entry.encoding,text,error);
    size_t consumed = 0;
    if (!TextEncoding::decodeAvailable(bytes,"UTF-8",text,consumed,error)) return false;
    if (consumed != bytes.size()) { error = "恢复版本包含不完整的 UTF-8 字符。"; text.clear(); return false; }
    return true;
}
}
VersionHistory App::historyStore() const {
    return VersionHistory(host_.stateDirectory().empty() ? std::string() :
                          (fs::u8path(host_.stateDirectory())/"history").u8string(),
                          ResourceLimits::mib(settings_.resources.recoverySnapshotMiB));
}
HistoryPolicy App::historyPolicy() const {
    return {settings_.historyVersions,settings_.historyDays,settings_.historyMiB};
}
std::vector<HistoryEntry> App::historyEntries() const { return historyStore().list(); }
bool App::historyText(const std::string &id,std::string &text,std::string &error) const {
    HistoryEntry entry; std::string bytes;
    if (!historyStore().read(id,entry,bytes,error)) return false;
    return decodeVersion(entry,bytes,text,error);
}
bool App::historyPreview(const std::string &id,std::string &text,std::string &error) const {
    HistoryEntry entry; std::string bytes;
    bool limited = false;
    const bool complete = historyStore().stream(id,entry,[&](const char *data,size_t count) {
        const auto take = std::min(count,65540-bytes.size()); bytes.append(data,take);
        if (bytes.size() >= 65540) { limited = true; return false; }
        return true;
    },error);
    if (!complete && !limited) return false;
    error.clear();
    if (!limited) return decodeVersion(entry,bytes,text,error);
    const auto codec = entry.recovery && !entry.raw ? "UTF-8" : TextEncoding::codecName(entry.encoding);
    size_t consumed = 0;
    if (!TextEncoding::decodeAvailable(bytes,codec,text,consumed,error)) return false;
    if ((entry.raw || !entry.recovery) && text.compare(0,3,"\xef\xbb\xbf") == 0) text.erase(0,3);
    text += "\n…预览显示首段，恢复会载入完整版本。"; return true;
}
bool App::captureDiskVersion(const DiskDocument &document,DiskDocument::Progress &progress,std::string &error) {
    if (!settings_.recoveryVersions || !canWriteState()) return true;
    return historyStore().captureStream(document.path(),document.path(),document.encoding(),document.size(),
        [&](const FileByteSink &sink,std::string &failure) { return document.exportBytes(sink,progress,failure); },
        true,historyPolicy(),error);
}
bool App::deleteVersion(const std::string &id) {
    if (stateLock_ == -1) { host_.alert("配置目录正在被其他实例使用，不能删除历史版本。"); return false; }
    std::string error;
    if (!historyStore().remove(id,error)) { host_.alert(error); return false; }
    return true;
}
bool App::restoreVersion(const std::string &id) {
    HistoryEntry entry; std::string bytes, text, error;
    const auto store = historyStore();
    const auto entries = store.list();
    const auto found = std::find_if(entries.begin(),entries.end(),[&](const auto &e) { return e.id == id; });
    if (found != entries.end() && found->size > DiskDocument::NormalLimit) {
        if (!host_.restorePagedVersion(store,*found,error)) {
            host_.alert(error.empty() ? "当前宿主无法恢复分页版本。" : error); return false;
        }
        return true;
    }
    if (!historyStore().read(id,entry,bytes,error) ||
        !decodeVersion(entry,bytes,text,error)) {
        host_.alert(error); return false;
    }
    onCommand(CmdNew);
    auto *doc = active();
    if (!doc) return false;
    doc->encoding = entry.encoding;
    doc->savedEncoding = entry.encoding;
    send(SCI_ADDTEXT,text.size(),reinterpret_cast<intptr_t>(text.data()));
    // Restored work is deliberately an unsaved copy, even if the source file still exists.
    doc->modified = true;
    send(SCI_GOTOPOS,0); touchTitles();
    host_.setStatus("已恢复为未保存副本："+entry.source);
    return true;
}
bool App::checkpointVersions(std::string &error) {
    if (!settings_.recoveryVersions) return true;
    auto store = historyStore();
    for (auto &doc : docs_) {
        if (doc.transient || (!doc.modified && !sendTo(doc.id,SCI_GETMODIFY))) continue;
        if (static_cast<uint64_t>(sendTo(doc.id,SCI_GETLENGTH)) > ResourceLimits::mib(settings_.resources.recoverySnapshotMiB)) {
            error = "普通文档超过恢复版本内存预算；请在资源设置中调整。"; return false;
        }
        if (doc.recoveryKey.empty()) {
            std::error_code ec;
            doc.recoveryKey = doc.path.empty() ?
                "untitled-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(doc.id) :
                fs::absolute(fs::u8path(doc.path),ec).lexically_normal().u8string();
            if (ec) { error = "无法识别恢复文档路径。"; return false; }
        }
        if (!store.capture(doc.path.empty() ? displayName(doc) : doc.path,doc.recoveryKey,doc.encoding,
                           documentText(doc.id),true,historyPolicy(),error)) return false;
    }
    return store.prune(historyPolicy(),error);
}
bool App::writeDocumentFile(const std::string &path,const std::string &bytes,const Doc &doc,std::string &error,bool periodic) {
    std::error_code ec;
    const auto target = fs::u8path(path);
    const auto status = fs::symlink_status(target,ec);
    if (ec && ec != std::errc::no_such_file_or_directory) { error = ec.message(); return false; }
    if (!fs::exists(status)) return !periodic && writeFileAtomic(path,bytes,error);
    if (!fs::is_regular_file(status)) { error = "目标不是普通文件，未覆盖。"; return false; }
    bool readOnly = false;
    if (!fileReadOnly(path,readOnly,error)) return false;
    if (readOnly) { error = "文件具有系统只读属性，请先取消该属性或另存为新文件。"; return false; }
    std::string previous;
    if (!readFileBounded(path,static_cast<size_t>(ResourceLimits::mib(settings_.resources.ordinarySaveMiB)),previous,error))
        return false;
    if (periodic && (!doc.savedDiskHashKnown || diskHash(previous) != doc.savedDiskHash)) return false;
    if (previous == bytes) return true;
    if (settings_.backupOnSave && settings_.backupMode) {
        std::string backup;
        if (!backupFilePath(path,settings_,backup,error)) return false;
        fs::create_directories(fs::u8path(backup).parent_path(),ec);
        if (ec) { error = "无法创建备份目录："+ec.message(); return false; }
        if (!writeFileAtomic(backup,previous,error)) return false;
    }
    if (settings_.backupOnSave && stateLock_ != -1 && !host_.stateDirectory().empty()) {
        auto encoding = doc.savedEncoding;
        const bool same = path == doc.path || fs::equivalent(target,fs::u8path(doc.path),ec);
        if (!same) {
            std::string text;
            if (!TextEncoding::decode(previous,text,encoding,error)) return false;
        }
        const auto key = fs::absolute(target,ec).lexically_normal().u8string();
        if (ec) { error = "无法识别备份路径。"; return false; }
        if (!historyStore().capture(path,key,encoding,previous,false,historyPolicy(),error)) return false;
    }
    return replaceFileChecked(path,previous,bytes,error);
}

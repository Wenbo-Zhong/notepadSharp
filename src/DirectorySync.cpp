#include "DirectorySync.h"
#include "AtomicFile.h"
#include "picosha2.h"
#include "pugixml.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <random>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;
namespace {
void check(bool ok,const std::string &error) { if (!ok) throw std::runtime_error(error); }
void cancelled(DirectorySyncProgress &p) { check(!p.cancel,"目录同步已取消，未发布部分结果。"); }
bool within(const fs::path &path,const fs::path &root) {
    auto a = path.begin(),b = root.begin();
    for (;b != root.end();++a,++b) if (a == path.end() || *a != *b) return false;
    return true;
}
bool relativePath(const std::string &text) {
    const auto p = fs::u8path(text);
    if (text.empty() || text.size() > 4096 || p.is_absolute() || p.has_root_name() || p.has_root_directory()) return false;
    for (const auto &part : p) if (part == "." || part == ".." || part.empty()) return false;
    return text.find('\0') == std::string::npos && p.generic_u8string() == text;
}
fs::path rootPath(const std::string &text) {
    const auto p = fs::u8path(text);
    check(fs::is_directory(fs::symlink_status(p)),"同步根路径必须是普通目录，不跟随符号链接。");
    const auto result = fs::canonical(p);
    check(result.has_parent_path() && result != result.root_path(),"不能同步文件系统根目录。");
    return result;
}
DirectorySyncEntry entry(const DirectorySyncTree &tree,const std::string &name) {
    const auto i = tree.find(name); return i == tree.end() ? DirectorySyncEntry{} : i->second;
}
DirectorySyncEntry hashFile(const fs::path &path,DirectorySyncProgress &progress) {
    check(fs::is_regular_file(fs::symlink_status(path)),"同步文件不是普通文件。");
    const auto expected = fs::file_size(path);
    const auto time = fs::last_write_time(path).time_since_epoch().count();
    std::ifstream in(path,std::ios::binary); picosha2::hash256_one_by_one hasher;
    std::array<char,65536> bytes{}; uint64_t size = 0;
    check(!!in,"同步文件无法读取。");
    while (in) {
        cancelled(progress);
        in.read(bytes.data(),bytes.size()); const auto n = static_cast<size_t>(in.gcount());
        hasher.process(bytes.begin(),bytes.begin()+n); size += n; progress.bytes += n;
    }
    check(!in.bad() && size == expected && fs::file_size(path) == expected &&
        fs::last_write_time(path).time_since_epoch().count() == time &&
        fs::is_regular_file(fs::symlink_status(path)),"同步文件读取期间发生变化。");
    hasher.finish();
    return {DirectorySyncKind::File,picosha2::get_hash_hex_string(hasher),size};
}
void digestDirectories(DirectorySyncTree &tree) {
    // Length-prefixed names make directory hashes unambiguous even for unusual file names.
    std::map<std::string,std::string> children;
    for (auto i = tree.rbegin();i != tree.rend();++i) {
        auto &node = i->second;
        if (node.kind == DirectorySyncKind::Directory)
            node.hash = picosha2::hash256_hex_string(children[i->first]);
        if (i->first.empty()) continue;
        const auto path = fs::u8path(i->first);
        const auto name = path.filename().generic_u8string();
        children[path.parent_path().generic_u8string()] += std::to_string(name.size())+":"+name+
            ":"+std::to_string(static_cast<int>(node.kind))+":"+node.hash+":"+std::to_string(node.bytes)+";";
    }
}
DirectorySyncTree scan(const fs::path &root,DirectorySyncProgress &progress,size_t limit) {
    check(fs::is_directory(fs::symlink_status(root)),"目录已消失或变为符号链接。");
    DirectorySyncTree tree{{"",{DirectorySyncKind::Directory,{},{}}}};
    for (fs::recursive_directory_iterator i(root),end;i != end;++i) {
        cancelled(progress);
        const auto relative = i->path().lexically_relative(root).generic_u8string();
        check(relativePath(relative),"目录包含不可同步的路径。");
        check(tree.size() <= limit,"目录条目超过同步预览限额。");
        const auto status = i->symlink_status();
        if (fs::is_directory(status)) tree[relative] = {DirectorySyncKind::Directory,{},0};
        else {
            check(fs::is_regular_file(status),"目录包含符号链接或特殊文件，未开始同步："+relative);
            tree[relative] = hashFile(i->path(),progress);
        }
    }
    digestDirectories(tree); return tree;
}
void copyFile(const fs::path &from,const fs::path &to,const DirectorySyncEntry &expected,DirectorySyncProgress &progress) {
    check(fs::is_regular_file(fs::symlink_status(from)),"复制源文件已变化。");
    const auto permissions = fs::status(from).permissions();
    const auto time = fs::last_write_time(from);
    std::string error;
    const bool ok = writeStreamAtomic(to.u8string(),[&](const FileByteSink &sink,std::string &failure) {
        try {
        std::ifstream in(from,std::ios::binary); std::array<char,65536> bytes{};
        picosha2::hash256_one_by_one hash; uint64_t size = 0;
        check(!!in,"无法打开复制源。");
        while (in) {
            cancelled(progress); in.read(bytes.data(),bytes.size()); const auto n = static_cast<size_t>(in.gcount());
            hash.process(bytes.begin(),bytes.begin()+n); size += n; progress.bytes += n;
            if (!sink(bytes.data(),n)) return false;
        }
        hash.finish();
        check(!in.bad() && size == expected.bytes && picosha2::get_hash_hex_string(hash) == expected.hash,
            "源文件在预览后变化。");
        return true;
        } catch (const std::exception &e) { failure = e.what(); return false; }
    },{},error);
    check(ok,error); fs::permissions(to,permissions); fs::last_write_time(to,time);
}
bool under(const std::string &path,const std::string &parent) {
    return parent.empty() || path == parent ||
        (path.size() > parent.size() && path.compare(0,parent.size(),parent) == 0 && path[parent.size()] == '/');
}
void copyTree(const fs::path &from,const fs::path &to,const DirectorySyncTree &tree,
              const std::string &subtree,DirectorySyncProgress &progress) {
    // Staging directories stay writable until all subtree replacements have finished.
    for (const auto &[name,node] : tree) {
        if (!under(name,subtree)) continue;
        cancelled(progress); const auto dest = to/fs::u8path(name);
        if (node.kind == DirectorySyncKind::Directory) fs::create_directories(dest);
        else { fs::create_directories(dest.parent_path()); copyFile(from/fs::u8path(name),dest,node,progress); }
    }
}
void copyDirectoryTime(const fs::path &from,const fs::path &to) {
#ifdef _WIN32
    // MinGW's last_write_time setter opens the path as a file, which fails for directories.
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(from.c_str(),GetFileExInfoStandard,&data))
        throw fs::filesystem_error("read directory time",from,{static_cast<int>(GetLastError()),std::system_category()});
    HANDLE dir = CreateFileW(to.c_str(),FILE_WRITE_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (dir == INVALID_HANDLE_VALUE)
        throw fs::filesystem_error("open directory for timestamp",to,{static_cast<int>(GetLastError()),std::system_category()});
    const auto error = SetFileTime(dir,nullptr,nullptr,&data.ftLastWriteTime) ? ERROR_SUCCESS : GetLastError();
    CloseHandle(dir);
    if (error != ERROR_SUCCESS)
        throw fs::filesystem_error("set directory time",to,{static_cast<int>(error),std::system_category()});
#else
    fs::last_write_time(to,fs::last_write_time(from));
#endif
}
void directoryMetadata(const DirectorySyncPlan &plan,bool left,const fs::path &to,const DirectorySyncTree &tree) {
    for (auto i = tree.rbegin();i != tree.rend();++i) if (i->second.kind == DirectorySyncKind::Directory) {
        auto source = fs::u8path(left ? plan.sourceRoot : plan.targetRoot);
        for (const auto &item : plan.files)
            if (under(i->first,item.relative) && item.choice == (left ? DirectorySyncChoice::Right : DirectorySyncChoice::Left)) {
                source = fs::u8path(left ? plan.targetRoot : plan.sourceRoot); break;
            }
        const auto a = i->first.empty() ? source : source/fs::u8path(i->first);
        const auto b = i->first.empty() ? to : to/fs::u8path(i->first);
        std::error_code ec;
        if (fs::is_directory(fs::symlink_status(a,ec))) {
            copyDirectoryTime(a,b); fs::permissions(b,fs::status(a).permissions());
        }
    }
}
fs::path reserve(const fs::path &parent) {
    std::random_device random;
    for (int n = 0;n < 100;++n) {
        const auto path = parent/(".notepadsharp-sync-"+std::to_string(random())+"-"+std::to_string(random()));
        if (fs::create_directory(path)) {
            fs::permissions(path,fs::perms::owner_all); return path;
        }
    }
    throw std::runtime_error("无法创建同步事务目录。");
}
void removePrivate(const fs::path &path,bool strict = false) {
    if (path.empty()) return;
    std::error_code ec;
    // Copies may contain read-only directories.
    fs::permissions(path,fs::perms::owner_all,fs::perm_options::add,ec);
    for (fs::recursive_directory_iterator i(path,ec),end;!ec && i != end;i.increment(ec))
        if (i->is_directory(ec)) fs::permissions(i->path(),fs::perms::owner_all,fs::perm_options::add,ec);
    fs::remove_all(path,ec);
    if (strict) check(!ec,"无法准备目录删除："+ec.message());
}
std::string serialize(const pugi::xml_document &doc) {
    struct Writer : pugi::xml_writer {
        std::string text;
        void write(const void *data,size_t bytes) override {
            check(bytes <= 64*1024*1024-text.size(),"同步日志超过 64 MiB，未发布目录修改。");
            text.append(static_cast<const char *>(data),bytes);
        }
    } out;
    doc.save(out,"  "); return std::move(out.text);
}
void storeTree(pugi::xml_node parent,const char *name,const DirectorySyncTree &tree) {
    auto root = parent.append_child(name);
    for (const auto &[path,e] : tree) {
        auto node = root.append_child("entry");
        node.append_attribute("path") = path.c_str(); node.append_attribute("kind") = static_cast<int>(e.kind);
        node.append_attribute("hash") = e.hash.c_str(); node.append_attribute("bytes") = std::to_string(e.bytes).c_str();
    }
}
DirectorySyncTree loadTree(pugi::xml_node root) {
    DirectorySyncTree tree;
    check(!!root,"同步日志缺少目录快照。");
    for (auto n : root.children("entry")) {
        const std::string path = n.attribute("path").value(),hash = n.attribute("hash").value();
        const int kind = n.attribute("kind").as_int();
        check((path.empty() || relativePath(path)) && (kind == 1 || kind == 2) && hash.size() == 64 &&
            tree.size() <= 100000 && !tree.count(path),"同步日志快照无效。");
        tree[path] = {static_cast<DirectorySyncKind>(kind),hash,n.attribute("bytes").as_ullong()};
    }
    check(tree.count("") && tree.at("").kind == DirectorySyncKind::Directory,"同步日志缺少根目录。");
    const auto expected = tree; digestDirectories(tree);
    check(tree == expected,"同步日志目录校验失败。"); return tree;
}
std::string readOptional(const std::string &path) {
    if (path.empty()) return {};
    std::error_code ec; const auto status = fs::symlink_status(fs::u8path(path),ec);
    if (ec == std::errc::no_such_file_or_directory || !fs::exists(status)) return {};
    check(!ec && fs::is_regular_file(status),"同步状态文件无效。");
    std::string text,error; check(readFileBounded(path,64*1024*1024,text,error),error); return text;
}
struct Journal {
    fs::path left,right,a,b;
    std::string previous;
    DirectorySyncTree beforeLeft,beforeRight,afterLeft,afterRight;
    bool leftChanged = false,rightChanged = false,rolledBack = false;
};
Journal loadJournal(const std::string &path) {
    const auto text = readOptional(path); pugi::xml_document doc;
    check(!text.empty() && doc.load_buffer(text.data(),text.size()),"无法读取同步回滚日志。");
    const auto root = doc.child("DirectorySync1"); check(!!root,"同步回滚日志格式错误。");
    Journal j;
    j.previous = root.attribute("previous").value();
    j.left = fs::u8path(root.attribute("left").value()); j.right = fs::u8path(root.attribute("right").value());
    j.a = fs::u8path(root.attribute("backupLeft").value()); j.b = fs::u8path(root.attribute("backupRight").value());
    j.leftChanged = root.attribute("leftChanged").as_bool(); j.rightChanged = root.attribute("rightChanged").as_bool();
    j.rolledBack = root.attribute("rolledBack").as_bool();
    check(j.left.is_absolute() && j.right.is_absolute() && !within(j.left,j.right) && !within(j.right,j.left),
        "同步日志根路径无效。");
    const auto validBackup = [](const fs::path &backup,const fs::path &root) {
        return backup.parent_path() == root.parent_path() &&
            backup.filename().u8string().find(".notepadsharp-sync-") == 0 &&
            fs::is_directory(fs::symlink_status(backup));
    };
    check(validBackup(j.a,j.left) && validBackup(j.b,j.right) &&
        fs::u8path(path).lexically_normal() == (j.a/"transaction.xml").lexically_normal(),"同步备份位置无效。");
    j.beforeLeft = loadTree(root.child("beforeLeft")); j.beforeRight = loadTree(root.child("beforeRight"));
    j.afterLeft = loadTree(root.child("afterLeft")); j.afterRight = loadTree(root.child("afterRight"));
    return j;
}
void saveJournal(const Journal &j) {
    pugi::xml_document doc; auto root = doc.append_child("DirectorySync1");
    root.append_attribute("previous") = j.previous.c_str();
    root.append_attribute("left") = j.left.u8string().c_str(); root.append_attribute("right") = j.right.u8string().c_str();
    root.append_attribute("backupLeft") = j.a.u8string().c_str(); root.append_attribute("backupRight") = j.b.u8string().c_str();
    root.append_attribute("leftChanged") = j.leftChanged; root.append_attribute("rightChanged") = j.rightChanged;
    root.append_attribute("rolledBack") = j.rolledBack;
    storeTree(root,"beforeLeft",j.beforeLeft); storeTree(root,"beforeRight",j.beforeRight);
    storeTree(root,"afterLeft",j.afterLeft); storeTree(root,"afterRight",j.afterRight);
    std::string error; check(writeFileAtomic((j.a/"transaction.xml").u8string(),serialize(doc),error),error);
}
void publishState(const DirectorySyncPlan &plan,const std::string &journal) {
    if (plan.options.statePath.empty()) return;
    pugi::xml_document doc; doc.append_child("DirectorySyncState1").append_attribute("journal") = journal.c_str();
    std::string error;
    check(plan.stateBefore.empty() ? createFileExclusive(plan.options.statePath,serialize(doc),error) :
        replaceFileChecked(plan.options.statePath,plan.stateBefore,serialize(doc),error),error);
}
void basePlan(const std::string &left,const std::string &right,const DirectorySyncOptions &options,
              DirectorySyncPlan &plan,DirectorySyncProgress &progress) {
    const auto a = rootPath(left),b = rootPath(right);
    check(!fs::equivalent(a,b) && !within(a,b) && !within(b,a),"同步目录必须独立，不能相同或互相嵌套。");
    check(options.maxEntries > 0 && options.maxEntries <= 100000,"同步条目限额无效。");
    if (!options.statePath.empty()) {
        const auto state = fs::weakly_canonical(fs::u8path(options.statePath));
        check(!within(state,a) && !within(state,b),"同步状态必须保存在参与同步的目录之外。");
    }
    plan = {}; plan.sourceRoot = a.u8string(); plan.targetRoot = b.u8string(); plan.options = options;
    plan.leftTree = scan(a,progress,options.maxEntries); plan.rightTree = scan(b,progress,options.maxEntries);
    plan.stateBefore = readOptional(options.statePath);
}
DirectorySyncItem itemFor(const DirectorySyncPlan &plan,const std::string &name,DirectorySyncChoice choice) {
    DirectorySyncItem item; item.relative = name;
    item.left = entry(plan.leftTree,name); item.right = entry(plan.rightTree,name);
    item.sourceHash = item.left.hash; item.targetHash = item.right.hash; item.bytes = item.left.bytes;
    item.targetExists = item.right.kind != DirectorySyncKind::Missing; item.choice = choice;
    return item;
}
void unchanged(const fs::path &path,const DirectorySyncTree &expected,DirectorySyncProgress &progress,size_t limit) {
    check(scan(path,progress,limit) == expected,"目录在预览或同步后已变化，未覆盖："+path.u8string());
}
// Root swaps are brief and non-cancellable. Staging/hashing remains cancellable.
void swapRoot(const fs::path &root,const fs::path &backup) {
    check(!fs::exists(fs::symlink_status(backup/"before")),"事务备份路径已被占用。");
    fs::rename(root,backup/"before");
    try {
        check(!fs::exists(fs::symlink_status(root)),"原目录路径被其他程序占用。");
        fs::rename(backup/"new",root);
    } catch (...) { fs::rename(backup/"before",root); throw; }
}
void restoreRoot(const fs::path &root,const fs::path &backup) {
    fs::rename(root,backup/"new");
    try { fs::rename(backup/"before",root); }
    catch (...) { fs::rename(backup/"new",root); throw; }
}
}

std::string directorySyncLastTransaction(const std::string &statePath) {
    const auto text = readOptional(statePath); if (text.empty()) return {};
    pugi::xml_document doc;
    check(doc.load_buffer(text.data(),text.size()),"同步状态文件损坏。");
    const std::string path = doc.child("DirectorySyncState1").attribute("journal").value();
    check(!path.empty(),"同步状态缺少事务位置。"); return path;
}
std::string directorySyncStatePath(const std::string &stateDirectory,const std::string &a,const std::string &b) {
    if (stateDirectory.empty()) return {};
    const auto directory = fs::u8path(stateDirectory)/"directorySync";
    const auto left = rootPath(a).u8string(),right = rootPath(b).u8string();
    const auto state = fs::weakly_canonical(directory);
    check(!within(state,fs::u8path(left)) && !within(state,fs::u8path(right)),
        "同步状态必须保存在参与同步的目录之外。");
    fs::create_directories(directory);
    return (directory/(picosha2::hash256_hex_string(std::to_string(left.size())+":"+left+right)+".xml")).u8string();
}
bool prepareDirectorySync(const std::string &source,const std::string &target,const std::vector<std::string> &relative,
                          DirectorySyncPlan &plan,DirectorySyncProgress &progress,std::string &error) {
    error.clear();
    try {
        DirectorySyncPlan next; basePlan(source,target,{},next,progress);
        check(!relative.empty() && relative.size() <= next.options.maxEntries,"同步预览路径数量无效。");
        std::set<std::string> seen;
        for (const auto &name : relative) {
            cancelled(progress); check(relativePath(name) && seen.insert(name).second,"同步路径无效或重复。");
            const auto a = entry(next.leftTree,name),b = entry(next.rightTree,name);
            check(a.kind != DirectorySyncKind::Missing,"同步源文件不存在："+name);
            if (a == b || a.kind == DirectorySyncKind::Directory) continue;
            next.files.push_back(itemFor(next,name,DirectorySyncChoice::Left)); ++progress.files;
        }
        plan = std::move(next); return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
bool prepareDirectorySync(const std::string &left,const std::string &right,const DirectorySyncOptions &options,
                          DirectorySyncPlan &plan,DirectorySyncProgress &progress,std::string &error) {
    error.clear();
    try {
        DirectorySyncPlan next; basePlan(left,right,options,next,progress);
        DirectorySyncTree oldLeft,oldRight;
        if (!next.stateBefore.empty()) {
            auto journal = directorySyncLastTransaction(options.statePath); std::set<std::string> visited;
            while (!journal.empty()) {
                check(visited.insert(journal).second && visited.size() <= 10000,"同步基线历史无效。");
                const auto baseline = loadJournal(journal);
                check(baseline.left.u8string() == next.sourceRoot && baseline.right.u8string() == next.targetRoot,
                    "双向同步状态属于另一对目录。");
                if (!baseline.rolledBack) { oldLeft = baseline.afterLeft; oldRight = baseline.afterRight; break; }
                journal = baseline.previous;
            }
        }
        std::set<std::string> names;
        for (const auto *tree : {&next.leftTree,&next.rightTree}) for (const auto &[name,node] : *tree) if (!name.empty()) names.insert(name);
        std::vector<std::string> covered;
        for (const auto &name : names) {
            cancelled(progress);
            if (std::any_of(covered.begin(),covered.end(),[&](const auto &root) { return under(name,root); })) continue;
            const auto a = entry(next.leftTree,name),b = entry(next.rightTree,name);
            if (a == b || (a.kind == DirectorySyncKind::Directory && b.kind == DirectorySyncKind::Directory)) continue;
            auto choice = options.rightToLeft ? DirectorySyncChoice::Right : DirectorySyncChoice::Left;
            if (options.mode == DirectorySyncMode::Copy &&
                (options.rightToLeft ? b : a).kind == DirectorySyncKind::Missing) continue;
            if (options.mode == DirectorySyncMode::TwoWay) {
                const auto oldA = entry(oldLeft,name),oldB = entry(oldRight,name);
                const bool changedA = a != oldA,changedB = b != oldB;
                if (changedA && !changedB) choice = DirectorySyncChoice::Left;
                else if (changedB && !changedA) choice = DirectorySyncChoice::Right;
                else choice = DirectorySyncChoice::Conflict;
            }
            next.files.push_back(itemFor(next,name,choice)); ++progress.files;
            if (a.kind == DirectorySyncKind::Directory || b.kind == DirectorySyncKind::Directory) covered.push_back(name);
        }
        plan = std::move(next); return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
std::string directorySyncDescription(const DirectorySyncItem &item) {
    if (item.choice == DirectorySyncChoice::Conflict) return "冲突 · 双方修改 / 删除";
    if (item.choice == DirectorySyncChoice::Skip) return "跳过";
    const bool left = item.choice == DirectorySyncChoice::Left;
    const auto &from = left ? item.left : item.right,&to = left ? item.right : item.left;
    return std::string(left ? "左 → 右 · " : "右 → 左 · ")+
        (from.kind == DirectorySyncKind::Missing ? "删除" : to.kind == DirectorySyncKind::Missing ? "新建" : "替换")+
        (from.kind == DirectorySyncKind::Directory || to.kind == DirectorySyncKind::Directory ? "目录树" : "文件");
}
bool applyDirectorySync(const DirectorySyncPlan &plan,DirectorySyncProgress &progress,DirectorySyncResult &result) {
    result = {}; Journal j; bool swappedA = false,swappedB = false;
    try {
        j.left = rootPath(plan.sourceRoot); j.right = rootPath(plan.targetRoot);
        check(j.left.u8string() == plan.sourceRoot && j.right.u8string() == plan.targetRoot &&
            !fs::equivalent(j.left,j.right) && !within(j.left,j.right) && !within(j.right,j.left),"同步预览根目录无效。");
        std::set<std::string> names;
        for (const auto &item : plan.files) {
            check(relativePath(item.relative) && names.insert(item.relative).second &&
                item.left == entry(plan.leftTree,item.relative) && item.right == entry(plan.rightTree,item.relative),
                "同步预览条目无效。");
            check(item.choice != DirectorySyncChoice::Conflict,"请先逐项解决同步冲突。");
            check(item.choice == DirectorySyncChoice::Left || item.choice == DirectorySyncChoice::Right ||
                item.choice == DirectorySyncChoice::Skip,"同步方向无效。");
            if (item.choice == DirectorySyncChoice::Left) j.rightChanged = true;
            if (item.choice == DirectorySyncChoice::Right) j.leftChanged = true;
        }
        for (const auto &item : plan.files) {
            for (auto parent = fs::u8path(item.relative).parent_path();!parent.empty();parent = parent.parent_path())
                check(!names.count(parent.generic_u8string()),"同步预览包含重叠的目录操作。");
        }
        unchanged(j.left,plan.leftTree,progress,plan.options.maxEntries);
        unchanged(j.right,plan.rightTree,progress,plan.options.maxEntries);
        check(readOptional(plan.options.statePath) == plan.stateBefore,"同步基线已被另一项操作更新。");
        j.beforeLeft = plan.leftTree; j.beforeRight = plan.rightTree;
        if (!plan.stateBefore.empty()) j.previous = directorySyncLastTransaction(plan.options.statePath);
        j.a = reserve(j.left.parent_path()); j.b = reserve(j.right.parent_path());
        if (j.leftChanged) { fs::create_directory(j.a/"new"); copyTree(j.left,j.a/"new",plan.leftTree,"",progress); }
        if (j.rightChanged) { fs::create_directory(j.b/"new"); copyTree(j.right,j.b/"new",plan.rightTree,"",progress); }
        for (const auto &item : plan.files) {
            cancelled(progress); if (item.choice == DirectorySyncChoice::Skip) continue;
            const bool left = item.choice == DirectorySyncChoice::Left;
            const auto dest = (left ? j.b : j.a)/"new";
            removePrivate(dest/fs::u8path(item.relative),true);
        }
        // Complete removals before any insertion: case-only names may alias on
        // the destination volume and must not delete a just-created replacement.
        for (const auto &item : plan.files) {
            cancelled(progress); if (item.choice == DirectorySyncChoice::Skip) continue;
            const bool left = item.choice == DirectorySyncChoice::Left;
            const auto &from = left ? j.left : j.right; const auto dest = (left ? j.b : j.a)/"new";
            copyTree(from,dest,left ? plan.leftTree : plan.rightTree,item.relative,progress);
            ++progress.files;
        }
        j.afterLeft = j.leftChanged ? scan(j.a/"new",progress,plan.options.maxEntries) : plan.leftTree;
        j.afterRight = j.rightChanged ? scan(j.b/"new",progress,plan.options.maxEntries) : plan.rightTree;
        if (j.leftChanged) directoryMetadata(plan,true,j.a/"new",j.afterLeft);
        if (j.rightChanged) directoryMetadata(plan,false,j.b/"new",j.afterRight);
        unchanged(j.left,plan.leftTree,progress,plan.options.maxEntries);
        unchanged(j.right,plan.rightTree,progress,plan.options.maxEntries);
        saveJournal(j); cancelled(progress);
        if (j.leftChanged) { swapRoot(j.left,j.a); swappedA = true; }
        if (j.rightChanged) { swapRoot(j.right,j.b); swappedB = true; }
        const auto journal = (j.a/"transaction.xml").u8string();
        publishState(plan,journal);
        for (const auto &item : plan.files) if (item.choice != DirectorySyncChoice::Skip) result.completed.push_back(item.relative);
        result.rollbackPath = journal; return true;
    } catch (const std::exception &e) {
        result.error = e.what();
        try {
            if (swappedB) { restoreRoot(j.right,j.b); swappedB = false; }
            if (swappedA) { restoreRoot(j.left,j.a); swappedA = false; }
            removePrivate(j.a); removePrivate(j.b);
        } catch (const std::exception &restore) {
            result.rollbackPath = (j.a/"transaction.xml").u8string();
            result.error += "\n自动回滚未完成："+std::string(restore.what())+"\n恢复日志："+result.rollbackPath;
        }
        return false;
    }
}
bool rollbackDirectorySync(const std::string &journal,DirectorySyncProgress &progress,DirectorySyncResult &result) {
    result = {}; Journal j;
    struct Side {
        fs::path root,backup;
        DirectorySyncTree before,after;
        // 1: complete publication; 2: interrupted between the two directory renames.
        int restore = 0;
        bool restored = false;
    };
    std::array<Side,2> sides;
    try {
        j = loadJournal(journal); check(!j.rolledBack,"该同步已回滚。");
        sides = {Side{j.left,j.a,j.beforeLeft,j.afterLeft},Side{j.right,j.b,j.beforeRight,j.afterRight}};
        for (auto &side : sides) {
            if (fs::exists(fs::symlink_status(side.backup/"before"))) {
                unchanged(side.backup/"before",side.before,progress,100000);
                if (fs::exists(fs::symlink_status(side.root))) {
                    unchanged(side.root,side.after,progress,100000);
                    check(!fs::exists(fs::symlink_status(side.backup/"new")),"同步事务的发布目录与临时目录同时存在。");
                    side.restore = 1;
                } else {
                    unchanged(side.backup/"new",side.after,progress,100000);
                    side.restore = 2;
                }
            } else {
                // This side was never published, or the automatic rollback already
                // restored it before the other side encountered a filesystem failure.
                unchanged(side.root,side.before,progress,100000);
                if (fs::exists(fs::symlink_status(side.backup/"new")))
                    unchanged(side.backup/"new",side.after,progress,100000);
            }
        }
        cancelled(progress);
        for (auto &side : sides) if (side.restore) {
            if (side.restore == 1) restoreRoot(side.root,side.backup);
            else fs::rename(side.backup/"before",side.root);
            side.restored = true;
        }
        j.rolledBack = true; saveJournal(j);
        removePrivate(j.a/"new"); removePrivate(j.b/"new");
        result.rolledBack = true; result.rollbackPath = journal; return true;
    } catch (const std::exception &e) {
        result.error = e.what();
        try {
            for (auto i = sides.rbegin();i != sides.rend();++i) if (i->restored) {
                if (i->restore == 1) swapRoot(i->root,i->backup);
                else fs::rename(i->root,i->backup/"before");
            }
        } catch (const std::exception &restore) {
            result.error += "\n回滚恢复未完成："+std::string(restore.what())+"\n恢复日志："+journal;
        }
        return false;
    }
}
DirectorySyncJob::DirectorySyncJob(std::string source,std::string target,std::vector<std::string> relative) {
    worker_ = std::thread([this,source = std::move(source),target = std::move(target),relative = std::move(relative)] {
        prepareDirectorySync(source,target,relative,plan_,progress,result_.error); done_ = true;
    });
}
DirectorySyncJob::DirectorySyncJob(std::string left,std::string right,DirectorySyncOptions options) {
    worker_ = std::thread([this,left = std::move(left),right = std::move(right),options = std::move(options)] {
        prepareDirectorySync(left,right,options,plan_,progress,result_.error); done_ = true;
    });
}
DirectorySyncJob::DirectorySyncJob(DirectorySyncPlan plan) : plan_(std::move(plan)) {
    worker_ = std::thread([this] { applyDirectorySync(plan_,progress,result_); done_ = true; });
}
DirectorySyncJob::DirectorySyncJob(std::string rollbackPath) {
    worker_ = std::thread([this,path = std::move(rollbackPath)] { rollbackDirectorySync(path,progress,result_); done_ = true; });
}
DirectorySyncJob::~DirectorySyncJob() { cancel(); if (worker_.joinable()) worker_.join(); }

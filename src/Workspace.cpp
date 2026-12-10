#include "Workspace.h"
#include "AtomicFile.h"
#include "TextEncoding.h"
#include "pugixml.hpp"
#include <algorithm>
#include <filesystem>
#include <sstream>
#include <set>
#include <iterator>
#include <atomic>
#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;
uint64_t nextWorkspaceIdentity() {
    static std::atomic<uint64_t> identity{0};
    return identity.fetch_add(1,std::memory_order_relaxed)+1;
}
namespace {
bool validText(const std::string &value, size_t limit) {
    std::string bytes, error;
    return !value.empty() && value.size() <= limit && value.find_first_of("\r\n") == std::string::npos &&
           value.find('\0') == std::string::npos && TextEncoding::encode(value, "UTF-8", bytes, error);
}
std::string normalized(const fs::path &path) {
    std::error_code ec;
    auto result = fs::weakly_canonical(path, ec);
    if (ec) { ec.clear(); result = fs::absolute(path, ec).lexically_normal(); }
    return ec ? std::string() : result.u8string();
}
bool samePath(const std::string &a, const std::string &b) {
    if (a == b) return true;
    std::error_code ec;
    return fs::equivalent(fs::u8path(a), fs::u8path(b), ec) && !ec;
}
std::vector<std::vector<size_t>> nodeChildren(const std::vector<WorkspaceNode> &nodes) {
    std::vector<std::vector<size_t>> children(nodes.size()+1);
    for (size_t i=0;i<nodes.size();++i)
        children[nodes[i].parent==SIZE_MAX ? nodes.size() : nodes[i].parent].push_back(i);
    return children;
}
std::vector<bool> subtreeNodes(const std::vector<WorkspaceNode> &nodes,size_t node) {
    const auto children=nodeChildren(nodes);
    std::vector<bool> included(nodes.size());
    std::vector<size_t> pending{node};
    while (!pending.empty()) {
        const auto index=pending.back(); pending.pop_back(); included[index]=true;
        pending.insert(pending.end(),children[index].begin(),children[index].end());
    }
    return included;
}
}
size_t Workspace::memoryBytes() const {
    size_t bytes = 0;
    for (const auto &p : projects_) {
        bytes += sizeof(WorkspaceProject)+p.name.size()+1;
        for (const auto &r : p.roots) bytes += sizeof(std::string)+r.size()+1;
        for (const auto &n : p.nodes) bytes += sizeof(WorkspaceNode)+n.name.size()+n.path.size()+2;
    }
    return bytes;
}
bool Workspace::fits(size_t addition,std::string &error) const {
    const auto budget = ResourceLimits::mib(limits_.workspaceMiB);
    const auto used = memoryBytes();
    if (used > budget || addition > budget-used) { error = "工作区元数据超过设置中的资源预算。"; return false; }
    return true;
}
bool Workspace::addProject(const std::string &name, std::string &error) {
    if (!fits(sizeof(WorkspaceProject)+name.size()+1,error)) return false;
    if (!validText(name, ResourceLimits::mib(limits_.workspaceMiB)) || std::any_of(projects_.begin(), projects_.end(),
        [&](const auto &p) { return p.name == name; })) { error = "项目名称为空、过长或重复。"; return false; }
    projects_.push_back({name, {}, {}}); return true;
}
bool Workspace::renameProject(size_t project, const std::string &name, std::string &error) {
    if (project >= projects_.size() || !validText(name, ResourceLimits::mib(limits_.workspaceMiB))) { error = "项目或名称无效。"; return false; }
    for (size_t i = 0; i < projects_.size(); ++i)
        if (i != project && projects_[i].name == name) { error = "项目名称重复。"; return false; }
    if (name.size() > projects_[project].name.size() && !fits(name.size()-projects_[project].name.size(),error)) return false;
    projects_[project].name = name; return true;
}
bool Workspace::removeProject(size_t project) {
    if (project >= projects_.size()) return false;
    projects_.erase(projects_.begin() + project); return true;
}
bool Workspace::moveProject(size_t project,int direction) {
    if (project >= projects_.size() || !direction || (direction < 0 ? project == 0 : project+1 >= projects_.size()))
        return false;
    std::swap(projects_[project],projects_[direction < 0 ? project-1 : project+1]);
    return true;
}
bool Workspace::addRoot(size_t project, const std::string &path, std::string &error) {
    if (project >= projects_.size() || !validText(path, ResourceLimits::mib(limits_.workspaceMiB))) { error = "项目或目录路径无效。"; return false; }
    const auto root = normalized(fs::u8path(path));
    if (root.empty()) { error = "无法解析目录路径。"; return false; }
    if (!fits(sizeof(std::string)+root.size()+1,error)) return false;
    auto &roots = projects_[project].roots;
    if (std::any_of(roots.begin(), roots.end(), [&](const auto &r) { return samePath(root, r); })) {
        error = "项目已包含这个目录。"; return false;
    }
    roots.push_back(root); return true;
}
bool Workspace::removeRoot(size_t project, size_t root) {
    if (project >= projects_.size() || root >= projects_[project].roots.size()) return false;
    auto &roots = projects_[project].roots; roots.erase(roots.begin() + root); return true;
}
bool Workspace::addNode(size_t project,size_t parent,const std::string &name,const std::string &path,std::string &error) {
    if (project >= projects_.size() || !validText(name,ResourceLimits::mib(limits_.workspaceMiB))) {
        error = "项目或节点名称无效。"; return false;
    }
    auto &nodes = projects_[project].nodes;
    if (parent != SIZE_MAX && (parent >= nodes.size() || !nodes[parent].path.empty())) {
        error = "文件不能包含子节点。"; return false;
    }
    if (!fits(sizeof(WorkspaceNode)+name.size()+path.size()+2,error)) return false;
    nodes.push_back({name,path,parent}); return true;
}
bool Workspace::addFolder(size_t project,size_t parent,const std::string &name,std::string &error) {
    return addNode(project,parent,name,{},error);
}
bool Workspace::addFile(size_t project,size_t parent,const std::string &path,std::string &error) {
    if (!validText(path,ResourceLimits::mib(limits_.workspaceMiB))) { error = "文件路径无效。"; return false; }
    const auto file = normalized(fs::u8path(path));
    if (file.empty()) { error = "无法解析文件路径。"; return false; }
    return addNode(project,parent,fs::u8path(file).filename().u8string(),file,error);
}
bool Workspace::addDirectory(size_t project,size_t parent,const std::string &path,std::string &error) {
    error.clear();
    if (project >= projects_.size() || (parent != SIZE_MAX &&
        (parent >= projects_[project].nodes.size() || !projects_[project].nodes[parent].path.empty()))) {
        error = "请选择项目或虚拟文件夹。"; return false;
    }
    const auto root = normalized(fs::u8path(path));
    if (path.empty() || root.empty()) { error = "目录路径无效。"; return false; }
    auto &nodes = projects_[project].nodes;
    const auto budget = ResourceLimits::mib(limits_.workspaceMiB);
    auto bytes = memoryBytes();
    std::vector<WorkspaceNode> added;
    const auto reserve = [&](const WorkspaceNode &node) {
        const auto cost = sizeof(WorkspaceNode)+node.name.size()+node.path.size()+2;
        if (!validText(node.name,budget) || (!node.path.empty() && !validText(node.path,budget))) {
            error = "目录中的文件或文件夹名称无效。"; return false;
        }
        if (bytes > budget || cost > budget-bytes) { error = "工作区元数据超过设置中的资源预算。"; return false; }
        bytes += cost; return true;
    };
    struct Directory {
        std::string path;
        fs::directory_iterator cursor;
        size_t parent;
        std::vector<WorkspaceNode> files;
    };
    std::vector<Directory> pending;
    std::set<std::string> active;
    const auto enter = [&](const std::string &directory,size_t folder) {
        if (active.count(directory)) { error = "目录引用形成循环："+directory; return false; }
        std::error_code ec;
        fs::directory_iterator cursor(fs::u8path(directory),ec);
        if (ec) { error = "无法读取目录："+directory+"（"+ec.message()+"）"; return false; }
        active.insert(directory); pending.push_back({directory,std::move(cursor),folder,{}}); return true;
    };
    if (!enter(root,parent)) return false;
    while (!pending.empty()) {
        auto &directory = pending.back();
        if (directory.cursor == fs::directory_iterator{}) {
            added.insert(added.end(),std::make_move_iterator(directory.files.begin()),std::make_move_iterator(directory.files.end()));
            active.erase(directory.path); pending.pop_back(); continue;
        }
        const auto entry = *directory.cursor;
        std::error_code ec; directory.cursor.increment(ec);
        if (ec) { error = "读取目录失败："+directory.path+"（"+ec.message()+"）"; return false; }
        const auto status = entry.status(ec);
        if (ec) { error = "无法读取目录项："+entry.path().u8string()+"（"+ec.message()+"）"; return false; }
        const auto name = entry.path().filename().u8string();
        if (fs::is_directory(status)) {
#ifdef _WIN32
            const auto attributes = GetFileAttributesW(entry.path().c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES) { error = "无法读取目录属性："+entry.path().u8string(); return false; }
            if (attributes & FILE_ATTRIBUTE_HIDDEN) continue;
#else
            if (!name.empty() && name.front() == '.') continue;
#endif
            const auto child = normalized(entry.path());
            if (child.empty()) { error = "目录路径无效："+entry.path().u8string(); return false; }
            WorkspaceNode folder{name,{},directory.parent};
            if (!reserve(folder)) return false;
            const auto index = nodes.size()+added.size(); added.push_back(std::move(folder));
            if (!enter(child,index)) return false;
        } else if (fs::is_regular_file(status)) {
            const auto file = normalized(entry.path());
            WorkspaceNode node{name,file,directory.parent};
            if (file.empty() || !reserve(node)) {
                if (error.empty()) error = "文件路径无效："+entry.path().u8string();
                return false;
            }
            directory.files.push_back(std::move(node));
        }
    }
    nodes.insert(nodes.end(),std::make_move_iterator(added.begin()),std::make_move_iterator(added.end()));
    return true;
}
bool Workspace::setFilePath(size_t project,size_t node,const std::string &path,std::string &error) {
    error.clear();
    if (project >= projects_.size() || node >= projects_[project].nodes.size() ||
        projects_[project].nodes[node].path.empty() || !validText(path,ResourceLimits::mib(limits_.workspaceMiB))) {
        error = "文件节点或路径无效。"; return false;
    }
    auto file = normalized(fs::u8path(path));
    const auto name = fs::u8path(file).filename().u8string();
    if (file.empty() || !validText(name,ResourceLimits::mib(limits_.workspaceMiB))) { error = "文件路径无效。"; return false; }
    auto &entry = projects_[project].nodes[node];
    const auto oldBytes = entry.name.size()+entry.path.size(),newBytes = name.size()+file.size();
    if (newBytes > oldBytes && !fits(newBytes-oldBytes,error)) return false;
    entry.path=std::move(file); entry.name=name; return true;
}
bool Workspace::renameNode(size_t project,size_t node,const std::string &name,std::string &error) {
    if (project >= projects_.size() || node >= projects_[project].nodes.size() ||
        !validText(name,ResourceLimits::mib(limits_.workspaceMiB))) { error = "节点或名称无效。"; return false; }
    auto &entry = projects_[project].nodes[node];
    if (!entry.path.empty()) return setFilePath(project,node,(fs::u8path(entry.path).parent_path()/fs::u8path(name)).u8string(),error);
    if (name.size() > entry.name.size() && !fits(name.size()-entry.name.size(),error)) return false;
    entry.name = name; return true;
}
bool Workspace::removeNode(size_t project,size_t node) {
    if (project >= projects_.size() || node >= projects_[project].nodes.size()) return false;
    auto &nodes = projects_[project].nodes;
    const auto removed=subtreeNodes(nodes,node);
    std::vector<size_t> mapping(nodes.size(),SIZE_MAX);
    size_t next=0;
    for (size_t i=0;i<nodes.size();++i) if (!removed[i]) mapping[i]=next++;
    std::vector<WorkspaceNode> retained; retained.reserve(next);
    for (size_t i=0;i<nodes.size();++i) if (!removed[i]) {
        auto entry=std::move(nodes[i]);
        if (entry.parent != SIZE_MAX) entry.parent=mapping[entry.parent];
        retained.push_back(std::move(entry));
    }
    nodes=std::move(retained); return true;
}
size_t Workspace::siblingNode(size_t project,size_t node,int direction) const {
    if (project >= projects_.size() || node >= projects_[project].nodes.size() || !direction) return SIZE_MAX;
    const auto &nodes=projects_[project].nodes;
    if (direction < 0) {
        for (size_t i=node;i>0;--i) if (nodes[i-1].parent==nodes[node].parent) return i-1;
    } else {
        for (size_t i=node+1;i<nodes.size();++i) if (nodes[i].parent==nodes[node].parent) return i;
    }
    return SIZE_MAX;
}
bool Workspace::moveNode(size_t project,size_t node,int direction) {
    const auto sibling=siblingNode(project,node,direction);
    if (sibling==SIZE_MAX) return false;
    auto &nodes=projects_[project].nodes;
    std::swap(nodes[node],nodes[sibling]);
    for (auto &entry:nodes) {
        if (entry.parent==node) entry.parent=sibling;
        else if (entry.parent==sibling) entry.parent=node;
    }
    return true;
}
bool Workspace::moveNodeTo(size_t project,size_t node,size_t destination,size_t &parent,std::string &error) {
    error.clear();
    if (project>=projects_.size() || destination>=projects_.size() || node>=projects_[project].nodes.size() ||
        (parent!=SIZE_MAX && (parent>=projects_[destination].nodes.size() ||
            !projects_[destination].nodes[parent].path.empty()))) {
        error="请选择有效的文件或虚拟文件夹，并放到项目或虚拟文件夹中。"; return false;
    }
    auto &source=projects_[project].nodes;
    const bool sameProject=project==destination;
    if (sameProject) {
        if (source[node].parent==parent) { error="节点已经位于此目录中。"; return false; }
        for (auto ancestor=parent;ancestor!=SIZE_MAX;ancestor=source[ancestor].parent)
            if (ancestor==node) { error="不能将节点移到自身或自己的子目录中。"; return false; }
    }
    if (!fits(0,error)) return false;
    const auto moved=subtreeNodes(source,node);
    const auto count=static_cast<size_t>(std::count(moved.begin(),moved.end(),true));
    std::vector<size_t> mapping(source.size(),SIZE_MAX);
    size_t retainedCount=0;
    for (size_t i=0;i<source.size();++i) if (!moved[i]) mapping[i]=retainedCount++;
    const auto targetParent=sameProject && parent!=SIZE_MAX ? mapping[parent] : parent;
    auto next=sameProject ? retainedCount : projects_[destination].nodes.size();
    for (size_t i=0;i<source.size();++i) if (moved[i]) mapping[i]=next++;
    std::vector<WorkspaceNode> retained;
    retained.reserve(sameProject ? source.size() : retainedCount);
    for (size_t i=0;i<source.size();++i) if (!moved[i]) {
        auto entry=source[i];
        if (entry.parent!=SIZE_MAX) entry.parent=mapping[entry.parent];
        retained.push_back(std::move(entry));
    }
    std::vector<WorkspaceNode> target;
    auto &output=sameProject ? retained : target;
    if (!sameProject) {
        target=projects_[destination].nodes; target.reserve(target.size()+count);
    }
    for (size_t i=0;i<source.size();++i) if (moved[i]) {
        auto entry=source[i];
        entry.parent=i==node ? targetParent : mapping[entry.parent];
        output.push_back(std::move(entry));
    }
    source=std::move(retained);
    if (!sameProject) projects_[destination].nodes=std::move(target);
    parent=targetParent; return true;
}
std::vector<std::string> Workspace::searchRoots(const std::vector<size_t> &selection) const {
    std::vector<std::string> result;
    for (size_t i = 0; i < projects_.size(); ++i) {
        if (!selection.empty() && std::find(selection.begin(), selection.end(), i) == selection.end()) continue;
        for (const auto &root : projects_[i].roots)
            if (std::none_of(result.begin(), result.end(), [&](const auto &r) { return samePath(root, r); })) result.push_back(root);
        for (const auto &node : projects_[i].nodes) if (!node.path.empty())
            if (std::none_of(result.begin(), result.end(), [&](const auto &r) { return samePath(node.path,r); })) result.push_back(node.path);
    }
    return result;
}
bool Workspace::load(const std::string &path, std::string &error) {
    std::error_code ec;
    if (fs::file_size(fs::u8path(path), ec) > ResourceLimits::mib(limits_.workspaceMiB) || ec) {
        error = "工作区不存在或超过设置中的元数据预算。"; return false;
    }
    pugi::xml_document xml;
    const auto loaded = xml.load_file(fs::u8path(path).c_str(), pugi::parse_default, pugi::encoding_utf8);
    const bool original = bool(xml.child("NotepadPlus"));
    const auto node = original ? xml.child("NotepadPlus") : xml.child("NotepadSharpWorkspace");
    const std::string version = node.attribute("version").value();
    if (!loaded || !node || (!original && version != "1" && version != "2") ||
        xml.first_child() != node || node.next_sibling()) { error = "工作区 XML 格式或版本无效。"; return false; }
    Workspace parsed; parsed.limits_ = limits_;
    for (const auto project : node.children()) {
        if (std::string(project.name()) != "Project" || !parsed.addProject(project.attribute("name").value(), error)) return false;
        const auto projectIndex=parsed.projects_.size()-1;
        struct Pending { pugi::xml_node xml; size_t parent; };
        std::vector<Pending> pending;
        for (auto child=project.last_child();child;child=child.previous_sibling()) pending.push_back({child,SIZE_MAX});
        while (!pending.empty()) {
            const auto item=pending.back(); pending.pop_back();
            const std::string kind=item.xml.name();
            if (kind=="Root" && !original && item.parent==SIZE_MAX && !item.xml.first_child()) {
                if (!validText(item.xml.attribute("path").value(),ResourceLimits::mib(limits_.workspaceMiB))) { error="工作区目录路径无效。"; return false; }
                auto directory=fs::u8path(item.xml.attribute("path").value());
                if (directory.is_relative()) directory=fs::u8path(path).parent_path()/directory;
                if (!parsed.addRoot(projectIndex,directory.u8string(),error)) return false;
            } else if (kind=="Folder") {
                if (!parsed.addFolder(projectIndex,item.parent,item.xml.attribute("name").value(),error)) return false;
                const auto parent=parsed.projects_[projectIndex].nodes.size()-1;
                for (auto child=item.xml.last_child();child;child=child.previous_sibling()) pending.push_back({child,parent});
            } else if (kind=="File" && !item.xml.first_child()) {
                const std::string value=item.xml.attribute("name").value();
                if (!validText(value,ResourceLimits::mib(limits_.workspaceMiB))) { error="项目文件路径无效。"; return false; }
                auto file=fs::u8path(value);
#ifndef _WIN32
                // Windows-exported relative paths use backslashes on every host.
                std::string portable=value; std::replace(portable.begin(),portable.end(),'\\','/');
                file=fs::u8path(portable);
#endif
                if (file.is_relative()) file=fs::u8path(path).parent_path()/file;
                if (!parsed.addFile(projectIndex,item.parent,file.u8string(),error)) return false;
            } else { error="工作区包含无效节点："+kind; return false; }
        }
    }
    projects_ = std::move(parsed.projects_); return true;
}
bool Workspace::save(const std::string &path, std::string &error) const {
    pugi::xml_document xml;
    const bool original=std::none_of(projects_.begin(),projects_.end(),[](const auto &p) { return !p.roots.empty(); });
    auto node = xml.append_child(original ? "NotepadPlus" : "NotepadSharpWorkspace");
    if (!original) node.append_attribute("version") = "2";
    for (const auto &project : projects_) {
        auto p = node.append_child("Project"); p.append_attribute("name") = project.name.c_str();
        for (const auto &root : project.roots) p.append_child("Root").append_attribute("path") = root.c_str();
        const auto children=nodeChildren(project.nodes);
        struct Pending { size_t index; pugi::xml_node parent; };
        std::vector<Pending> pending;
        for (auto it=children.back().rbegin();it!=children.back().rend();++it) pending.push_back({*it,p});
        while (!pending.empty()) {
            auto item=pending.back(); pending.pop_back();
            const auto &entry=project.nodes[item.index];
            auto child=item.parent.append_child(entry.path.empty() ? "Folder" : "File");
            std::string value=entry.name;
            if (!entry.path.empty()) {
                const auto relative=fs::u8path(entry.path).lexically_relative(fs::u8path(normalized(fs::u8path(path).parent_path())));
                value=relative.empty() ? entry.path : relative.generic_u8string();
            }
            child.append_attribute("name")=value.c_str();
            for (auto it=children[item.index].rbegin();it!=children[item.index].rend();++it) pending.push_back({*it,child});
        }
    }
    std::ostringstream output; xml.save(output, "  ", pugi::format_default, pugi::encoding_utf8);
    if (output.str().size() > ResourceLimits::mib(limits_.workspaceMiB)) {
        error = "工作区文件超过设置中的元数据预算。"; return false;
    }
    return writeFileAtomic(path, output.str(), error);
}
bool Workspace::sameContent(const Workspace &other) const {
    if (projects_.size() != other.projects_.size()) return false;
    for (size_t p = 0;p < projects_.size();++p) {
        const auto &left = projects_[p],&right = other.projects_[p];
        if (left.name != right.name || left.roots != right.roots || left.nodes.size() != right.nodes.size()) return false;
        const auto leftChildren=nodeChildren(left.nodes),rightChildren=nodeChildren(right.nodes);
        std::vector<std::pair<size_t,size_t>> pending;
        const auto append=[&](size_t a,size_t b) {
            if (leftChildren[a].size()!=rightChildren[b].size()) return false;
            for (size_t n=0;n<leftChildren[a].size();++n)
                pending.emplace_back(leftChildren[a][n],rightChildren[b][n]);
            return true;
        };
        if (!append(left.nodes.size(),right.nodes.size())) return false;
        while (!pending.empty()) {
            const auto [a,b]=pending.back(); pending.pop_back();
            if (left.nodes[a].name!=right.nodes[b].name || left.nodes[a].path!=right.nodes[b].path ||
                !append(a,b)) return false;
        }
    }
    return true;
}

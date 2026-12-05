#include "Workspace.h"
#include "AtomicFile.h"
#include "TextEncoding.h"
#include "pugixml.hpp"
#include <algorithm>
#include <filesystem>
#include <sstream>

namespace fs = std::filesystem;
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
bool Workspace::renameNode(size_t project,size_t node,const std::string &name,std::string &error) {
    if (project >= projects_.size() || node >= projects_[project].nodes.size() ||
        !validText(name,ResourceLimits::mib(limits_.workspaceMiB))) { error = "节点或名称无效。"; return false; }
    auto &entry = projects_[project].nodes[node];
    if (!entry.path.empty()) { error = "项目文件的名称来自磁盘路径；请使用文件菜单中的重命名。"; return false; }
    if (name.size() > entry.name.size() && !fits(name.size()-entry.name.size(),error)) return false;
    entry.name = name; return true;
}
bool Workspace::removeNode(size_t project,size_t node) {
    if (project >= projects_.size() || node >= projects_[project].nodes.size()) return false;
    auto &nodes = projects_[project].nodes;
    std::vector<std::vector<size_t>> children(nodes.size());
    for (size_t i=0;i<nodes.size();++i) if (nodes[i].parent != SIZE_MAX) children[nodes[i].parent].push_back(i);
    std::vector<bool> removed(nodes.size());
    std::vector<size_t> pending{node};
    while (!pending.empty()) {
        const auto index=pending.back(); pending.pop_back(); removed[index]=true;
        pending.insert(pending.end(),children[index].begin(),children[index].end());
    }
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
bool Workspace::moveNode(size_t project,size_t node,int direction) {
    if (project >= projects_.size() || node >= projects_[project].nodes.size() || !direction) return false;
    auto &nodes=projects_[project].nodes;
    size_t sibling=SIZE_MAX;
    if (direction < 0) {
        for (size_t i=node;i>0;--i) if (nodes[i-1].parent==nodes[node].parent) { sibling=i-1; break; }
    } else {
        for (size_t i=node+1;i<nodes.size();++i) if (nodes[i].parent==nodes[node].parent) { sibling=i; break; }
    }
    if (sibling==SIZE_MAX) return false;
    std::swap(nodes[node],nodes[sibling]);
    for (auto &entry:nodes) {
        if (entry.parent==node) entry.parent=sibling;
        else if (entry.parent==sibling) entry.parent=node;
    }
    return true;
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
        std::vector<std::vector<size_t>> children(project.nodes.size()+1);
        for (size_t i=0;i<project.nodes.size();++i) {
            const auto parent=project.nodes[i].parent;
            children[parent==SIZE_MAX ? project.nodes.size() : parent].push_back(i);
        }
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

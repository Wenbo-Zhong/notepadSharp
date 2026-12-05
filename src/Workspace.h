#pragma once
#include <string>
#include <vector>
#include "ResourceLimits.h"

struct WorkspaceNode {
    std::string name, path; // Empty path denotes a virtual folder.
    size_t parent = SIZE_MAX;
};
struct WorkspaceProject {
    std::string name;
    std::vector<std::string> roots;
    std::vector<WorkspaceNode> nodes;
};
class Workspace {
public:
    const std::vector<WorkspaceProject> &projects() const { return projects_; }
    void setResourceLimits(const ResourceLimits &limits) { limits_ = limits; }
    const ResourceLimits &resourceLimits() const { return limits_; }
    bool addProject(const std::string &name, std::string &error);
    bool renameProject(size_t project, const std::string &name, std::string &error);
    bool removeProject(size_t project);
    bool addRoot(size_t project, const std::string &path, std::string &error);
    bool removeRoot(size_t project, size_t root);
    bool addFolder(size_t project, size_t parent, const std::string &name, std::string &error);
    bool addFile(size_t project, size_t parent, const std::string &path, std::string &error);
    bool renameNode(size_t project, size_t node, const std::string &name, std::string &error);
    bool removeNode(size_t project, size_t node);
    bool moveNode(size_t project, size_t node, int direction);
    std::vector<std::string> searchRoots(const std::vector<size_t> &projects = {}) const;
    bool load(const std::string &path, std::string &error);
    bool save(const std::string &path, std::string &error) const;
private:
    ResourceLimits limits_;
    size_t memoryBytes() const;
    bool fits(size_t addition,std::string &error) const;
    bool addNode(size_t project, size_t parent, const std::string &name, const std::string &path, std::string &error);
    std::vector<WorkspaceProject> projects_;
};

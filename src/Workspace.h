#pragma once
#include <string>
#include <vector>
#include "ResourceLimits.h"

uint64_t nextWorkspaceIdentity();

struct WorkspaceNode {
    std::string name, path; // Empty path denotes a virtual folder.
    size_t parent = SIZE_MAX;
    uint64_t identity = nextWorkspaceIdentity(); // In-memory identity; never serialized.
};
struct WorkspaceProject {
    std::string name;
    std::vector<std::string> roots;
    std::vector<WorkspaceNode> nodes;
    uint64_t identity = nextWorkspaceIdentity();
};
class Workspace {
public:
    const std::vector<WorkspaceProject> &projects() const { return projects_; }
    void setResourceLimits(const ResourceLimits &limits) { limits_ = limits; }
    const ResourceLimits &resourceLimits() const { return limits_; }
    bool addProject(const std::string &name, std::string &error);
    bool renameProject(size_t project, const std::string &name, std::string &error);
    bool removeProject(size_t project);
    bool moveProject(size_t project,int direction);
    bool addRoot(size_t project, const std::string &path, std::string &error);
    bool removeRoot(size_t project, size_t root);
    bool addFolder(size_t project, size_t parent, const std::string &name, std::string &error);
    bool addFile(size_t project, size_t parent, const std::string &path, std::string &error);
    bool addDirectory(size_t project,size_t parent,const std::string &path,std::string &error);
    bool setFilePath(size_t project,size_t node,const std::string &path,std::string &error);
    bool renameNode(size_t project, size_t node, const std::string &name, std::string &error);
    bool removeNode(size_t project, size_t node);
    bool moveNode(size_t project, size_t node, int direction);
    // On success, parent is updated to the destination's new index.
    bool moveNodeTo(size_t project,size_t node,size_t destination,size_t &parent,std::string &error);
    size_t siblingNode(size_t project,size_t node,int direction) const;
    std::vector<std::string> searchRoots(const std::vector<size_t> &projects = {}) const;
    bool load(const std::string &path, std::string &error);
    bool save(const std::string &path, std::string &error) const;
    bool sameContent(const Workspace &other) const;
private:
    ResourceLimits limits_;
    size_t memoryBytes() const;
    bool fits(size_t addition,std::string &error) const;
    bool addNode(size_t project, size_t parent, const std::string &name, const std::string &path, std::string &error);
    std::vector<WorkspaceProject> projects_;
};

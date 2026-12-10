#pragma once
#include "Workspace.h"

inline void runWorkspaceFileTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = temp/"workspace-files";
    fs::create_directories(root/"nested"/"deeper"); fs::create_directories(root/"empty");
    fs::create_directories(root/".hidden");
#ifdef _WIN32
    require(SetFileAttributesW((root/".hidden").c_str(),FILE_ATTRIBUTE_HIDDEN) != 0,
        "mark the recursive fixture directory hidden using native Windows attributes");
#endif
    std::string error;
    for (const auto &path : {root/"visible.cpp",root/".hidden.txt",root/"nested"/"inside.cpp",
        root/"nested"/"deeper"/"deep.cpp",root/".hidden"/"excluded.cpp"})
        require(writeFileAtomic(path.u8string(),"original disk content",error),"write recursive project fixture");
    Workspace workspace;
    require(workspace.addProject("Recursive",error) && workspace.addFolder(0,SIZE_MAX,"Existing",error) &&
        workspace.addDirectory(0,0,root.u8string(),error),"recursive import adds selected directory contents to a virtual folder");
    const auto &nodes = workspace.projects()[0].nodes;
    require(nodes.size() == 8 && workspace.searchRoots().size() == 4,
        "recursive import preserves nested and empty folders, excludes hidden directories and includes hidden files");
    const auto find = [&](const std::string &name) {
        for (size_t i = 0;i < nodes.size();++i) if (nodes[i].name == name) return i;
        return SIZE_MAX;
    };
    const auto nested = find("nested"),deeper = find("deeper"),deep = find("deep.cpp"),empty = find("empty"),
        visible = find("visible.cpp");
    require(nested != SIZE_MAX && deeper != SIZE_MAX && deep != SIZE_MAX && empty != SIZE_MAX && visible != SIZE_MAX &&
        nodes[nested].parent == 0 && nodes[deeper].parent == nested && nodes[deep].parent == deeper &&
        nodes[empty].parent == 0 && nodes[visible].parent == 0,"recursive virtual folder parents match the original directory hierarchy");
    require(workspace.renameNode(0,visible,"missing.cpp",error) && !fs::exists(root/"missing.cpp") &&
        fs::exists(root/"visible.cpp") && nodes[visible].path == (fs::weakly_canonical(root)/"missing.cpp").u8string(),
        "project file rename changes the reference and retains the disk file");
    require(workspace.setFilePath(0,visible,(root/"nested"/"inside.cpp").u8string(),error) &&
        nodes[visible].name == "inside.cpp" && fs::equivalent(fs::u8path(nodes[visible].path),root/"nested"/"inside.cpp"),
        "modifying a project file path updates its basename and reference");
    const auto output = temp/"recursive-project.xml";
    require(workspace.save(output.u8string(),error),"save recursively imported original project XML");
    Workspace restored;
    require(restored.load(output.u8string(),error) && restored.projects()[0].nodes.size() == nodes.size() &&
        restored.searchRoots() == workspace.searchRoots() && restored.sameContent(workspace),
        "recursive import and modified file references survive original XML roundtrip");

    std::error_code ec; fs::create_directory_symlink(root,root/"nested"/"loop",ec);
    if (!ec) {
        const auto before = workspace.searchRoots();
        require(!workspace.addDirectory(0,0,root.u8string(),error) && error.find("循环") != std::string::npos &&
            workspace.projects()[0].nodes.size() == 8 && workspace.searchRoots() == before,
            "directory reference cycles reject the entire import without partially changing the project");
        fs::remove(root/"nested"/"loop",ec);
    }
    require(!workspace.addDirectory(0,visible,root.u8string(),error) &&
        !workspace.addDirectory(0,0,(root/"absent").u8string(),error) && nodes.size() == 8,
        "invalid parent and unreadable directory imports preserve all project nodes");
    ResourceLimits limits; limits.workspaceMiB = 1;
    Workspace bounded; bounded.setResourceLimits(limits);
    const auto longName = std::string(ResourceLimits::mib(1)-sizeof(WorkspaceProject)-100,'n');
    require(bounded.addProject(longName,error),"prepare nearly full project metadata budget");
    require(!bounded.addDirectory(0,SIZE_MAX,root.u8string(),error) && bounded.projects()[0].nodes.empty() &&
        error.find("预算") != std::string::npos,
        "recursive import uses the adjustable metadata budget and leaves no partial tree when exhausted");
    require(workspace.addProject("Second",error) && workspace.addProject("Third",error) &&
        workspace.moveProject(0,1) && workspace.projects()[1].nodes.size()==8 &&
        workspace.moveProject(1,1) && workspace.projects()[2].name=="Recursive" &&
        !workspace.moveProject(2,1) && !workspace.moveProject(0,-1) &&
        !workspace.moveProject(SIZE_MAX,1) && !workspace.moveProject(1,0),
        "project sorting moves complete subtrees and rejects invalid or boundary moves");
    require(workspace.siblingNode(SIZE_MAX,0,1)==SIZE_MAX && workspace.siblingNode(2,SIZE_MAX,1)==SIZE_MAX &&
        workspace.siblingNode(2,0,0)==SIZE_MAX,"invalid sibling queries never resolve to the first node");
    require(workspace.save(output.u8string(),error) && restored.load(output.u8string(),error) &&
        restored.sameContent(workspace) && restored.projects()[2].nodes.size()==8,
        "project order and complete subtree data survive XML publication and restoration");
    Workspace reordered;
    require(reordered.addProject("Sorted tree",error) && reordered.addFolder(0,SIZE_MAX,"Left",error) &&
        reordered.addFolder(0,0,"Nested",error) && reordered.addFolder(0,SIZE_MAX,"Right",error) &&
        reordered.addFile(0,1,(root/"visible.cpp").u8string(),error) && reordered.moveNode(0,0,1),
        "prepare a sorted tree whose internal indices differ from its visual depth-first order");
    require(reordered.save(output.u8string(),error) && restored.load(output.u8string(),error) &&
        restored.sameContent(reordered),
        "workspace content comparison respects sibling order and hierarchy rather than incidental node indices");
    require(restored.moveNode(0,0,1) && !restored.sameContent(reordered),
        "workspace content comparison still detects a real change in sibling order");
    Workspace moved;
    require(moved.addProject("Source",error) && moved.addProject("Destination",error) &&
        moved.addFolder(0,SIZE_MAX,"Subtree",error) && moved.addFolder(0,0,"Nested",error) &&
        moved.addFile(0,1,(root/"visible.cpp").u8string(),error) &&
        moved.addFolder(0,SIZE_MAX,"Later target",error) &&
        moved.addFolder(1,SIZE_MAX,"Other target",error) && moved.addFolder(1,0,"Existing child",error),
        "prepare ordered source and destination project nodes for complete subtree transfer");
    const auto sourceIdentity=moved.projects()[0].identity,destinationIdentity=moved.projects()[1].identity;
    const auto subtreeIdentity=moved.projects()[0].nodes[0].identity,nestedIdentity=moved.projects()[0].nodes[1].identity;
    const auto sameCopy=moved;
    require(sourceIdentity!=destinationIdentity && subtreeIdentity!=nestedIdentity &&
        sameCopy.projects()[0].identity==sourceIdentity && sameCopy.projects()[0].nodes[0].identity==subtreeIdentity,
        "workspace entities have distinct transient identities retained by an in-memory snapshot");
    size_t target=3;
    require(moved.moveNodeTo(0,0,0,target,error) && target==0 && moved.projects()[0].nodes[0].name=="Later target" &&
        moved.projects()[0].nodes[1].parent==0 && moved.projects()[0].nodes[2].parent==1 &&
        moved.projects()[0].nodes[3].parent==2,
        "same-project transfer remaps a later destination and every nested parent without losing nodes");
    require(moved.projects()[0].identity==sourceIdentity && moved.projects()[0].nodes[1].identity==subtreeIdentity &&
        moved.projects()[0].nodes[2].identity==nestedIdentity,
        "same-project index remapping preserves complete subtree identities");
    target=0;
    require(moved.moveNodeTo(0,1,1,target,error) && target==0 && moved.projects()[0].nodes.size()==1 &&
        moved.projects()[1].nodes[2].name=="Subtree" && moved.projects()[1].nodes[2].parent==0 &&
        moved.projects()[1].nodes[3].parent==2 && moved.projects()[1].nodes[4].parent==3 &&
        fs::exists(root/"visible.cpp"),"cross-project transfer appends the subtree and preserves all existing references and files");
    require(moved.projects()[0].identity==sourceIdentity && moved.projects()[1].identity==destinationIdentity &&
        moved.projects()[1].nodes[2].identity==subtreeIdentity && moved.projects()[1].nodes[3].identity==nestedIdentity,
        "cross-project transfer retains every moved entity and both original project identities");
    const auto beforeMove=moved;
    for (auto invalid : {size_t(0),size_t(2),size_t(3),size_t(4)}) {
        target=invalid;
        require(!moved.moveNodeTo(1,2,1,target,error) && target==invalid && moved.sameContent(beforeMove),
            "self, descendant, current-parent and file destinations reject transfer without changing either project");
    }
    target=SIZE_MAX;
    require(!moved.moveNodeTo(SIZE_MAX,2,0,target,error) && !moved.moveNodeTo(1,SIZE_MAX,0,target,error) &&
        !moved.moveNodeTo(1,2,SIZE_MAX,target,error) && target==SIZE_MAX && moved.sameContent(beforeMove),
        "invalid source and project destinations preserve all tree data and output indices");
    require(moved.moveNodeTo(1,2,0,target,error) && target==SIZE_MAX && moved.projects()[0].nodes[1].parent==SIZE_MAX &&
        moved.projects()[0].nodes[2].parent==1 && moved.projects()[0].nodes[3].parent==2,
        "moving a complete subtree to another project root preserves its hierarchy");
    require(moved.save(output.u8string(),error) && restored.load(output.u8string(),error) && restored.sameContent(moved),
        "all transfer results retain their visual order and content through original XML roundtrip");
    require(restored.projects()[0].identity!=moved.projects()[0].identity &&
        restored.projects()[0].nodes[1].identity!=subtreeIdentity,
        "original XML creates fresh transient identities without changing serialized content");
    auto boundedMove=moved;
    require(boundedMove.addProject(std::string(ResourceLimits::mib(1),'b'),error),
        "prepare a workspace exceeding a subsequently reduced resource budget");
    boundedMove.setResourceLimits(limits);
    const auto beforeBudget=boundedMove; target=0;
    require(!boundedMove.moveNodeTo(0,1,1,target,error) && error.find("预算")!=std::string::npos &&
        target==0 && boundedMove.sameContent(beforeBudget),"transfer respects a reduced resource budget with no partial changes");
}

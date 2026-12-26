#pragma once
#include "DirectorySync.h"
#include "pugixml.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
inline void runDirectorySyncTests(const fs::path &temp) {
    const auto root = temp/"directory-transactions",left = root/"left",right = root/"right";
    fs::create_directories(left/"empty"); fs::create_directories(right/"obsolete"/"nested");
#ifdef _WIN32
    // A distinct timestamp catches silently skipping directory metadata on Windows.
    const auto empty = left/"empty";
    HANDLE dir = CreateFileW(empty.c_str(),FILE_WRITE_ATTRIBUTES,0,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    require(dir != INVALID_HANDLE_VALUE,"open empty directory for timestamp fixture");
    const SYSTEMTIME oldDate{2020,1,0,2,12,0,0,0};
    FILETIME oldTime{};
    const bool dated = SystemTimeToFileTime(&oldDate,&oldTime) && SetFileTime(dir,nullptr,nullptr,&oldTime);
    CloseHandle(dir);
    require(dated,"set empty directory timestamp fixture");
#else
    fs::last_write_time(left/"empty",fs::file_time_type::clock::now()-std::chrono::hours(24));
#endif
    write(left/"same","same"); write(right/"same","same");
    write(left/"updated","new"); write(right/"updated","old");
    write(left/"new",std::string("中\0data",8)); write(right/"obsolete"/"nested"/"gone","remove");
    fs::create_directories(right/"type"/"child"); write(left/"type","now file");
    DirectorySyncProgress progress; DirectorySyncPlan plan; DirectorySyncResult result;
    DirectorySyncOptions options; options.mode = DirectorySyncMode::Mirror;
    options.statePath = (root/"baseline.xml").u8string(); std::string error;
    const auto prepare = [&] {
        require(prepareDirectorySync(left.u8string(),right.u8string(),options,plan,progress,error),error);
    };
    const auto apply = [&] { require(applyDirectorySync(plan,progress,result),result.error); };
    const auto find = [&](const std::string &name) -> DirectorySyncItem & {
        const auto i = std::find_if(plan.files.begin(),plan.files.end(),[&](const auto &item) { return item.relative == name; });
        require(i != plan.files.end(),"expected synchronization item "+name); return *i;
    };
    prepare();
    require(plan.files.size() == 5 && find("obsolete").left.kind == DirectorySyncKind::Missing &&
        find("type").right.kind == DirectorySyncKind::Directory,"mirror previews tree deletion, empty directory and type replacement");
    require(readFile(right/"updated") == "old" && fs::exists(right/"obsolete"/"nested"/"gone"),"preview never mutates directories");
    apply(); const auto mirrorJournal = result.rollbackPath;
    require(readFile(right/"updated") == "new" && readFile(right/"new") == readFile(left/"new") &&
        fs::is_directory(right/"empty") && !fs::exists(right/"obsolete") && readFile(right/"type") == "now file",
        "mirror replaces complete desired tree including Unicode binary files and empty directories");
    require(fs::last_write_time(right/"empty") == fs::last_write_time(left/"empty"),
        "mirror preserves the empty directory's modification time");
    require(directorySyncLastTransaction(options.statePath) == mirrorJournal,"successful transaction persists baseline and rollback location");
    write(right/"same","external");
    require(!rollbackDirectorySync(mirrorJournal,progress,result) && readFile(right/"same") == "external" &&
        readFile(right/"updated") == "new","rollback refuses later external changes without partial restoration");
    write(right/"same","same");
    require(rollbackDirectorySync(mirrorJournal,progress,result) && result.rolledBack &&
        readFile(right/"updated") == "old" && fs::exists(right/"obsolete"/"nested"/"gone") &&
        !fs::exists(right/"new") && fs::is_directory(right/"type"/"child") && !fs::exists(right/"empty"),
        "durable journal rolls back every replaced, created and deleted path");
    prepare(); apply();
    options.mode = DirectorySyncMode::TwoWay;
    write(left/"updated","left edit"); write(right/"new","right edit");
    write(left/"left-only","from left"); write(right/"right-only","from right");
    fs::remove(left/"same");
    prepare();
    require(find("updated").choice == DirectorySyncChoice::Left && find("new").choice == DirectorySyncChoice::Right &&
        find("same").choice == DirectorySyncChoice::Left && find("same").left.kind == DirectorySyncKind::Missing,
        "baseline distinguishes left/right edits and propagated deletion");
    apply(); const auto twoWayJournal = result.rollbackPath;
    require(readFile(right/"updated") == "left edit" && readFile(left/"new") == "right edit" &&
        readFile(right/"left-only") == "from left" && readFile(left/"right-only") == "from right" && !fs::exists(right/"same"),
        "two-way commit publishes both roots from immutable inputs");
    {
        const auto bytes = readFile(fs::u8path(twoWayJournal)); pugi::xml_document log;
        require(log.load_buffer(bytes.data(),bytes.size()),"read persistent recovery journal");
        const auto backup = fs::u8path(log.child("DirectorySync1").attribute("backupRight").value());
        fs::rename(right,backup/"new");
    }
    require(rollbackDirectorySync(twoWayJournal,progress,result) && readFile(right/"updated") == "new" &&
        readFile(left/"new") != "right edit" && !fs::exists(right/"left-only") && !fs::exists(left/"right-only") &&
        fs::exists(right/"same"),"journal restores both roots after interruption between directory renames");
    prepare(); apply();
    write(left/"updated","conflict left"); write(right/"updated","conflict right");
    fs::remove(left/"new"); write(right/"new","edited while deleted");
    prepare();
    require(find("updated").choice == DirectorySyncChoice::Conflict && find("new").choice == DirectorySyncChoice::Conflict,
        "both edited and delete/modify cases require an explicit conflict resolution");
    require(!applyDirectorySync(plan,progress,result) && result.completed.empty() &&
        readFile(right/"updated") == "conflict right","unresolved conflict rejects the whole batch");
    find("updated").choice = DirectorySyncChoice::Left; find("new").choice = DirectorySyncChoice::Right;
    apply();
    require(readFile(right/"updated") == "conflict left" && readFile(left/"new") == "edited while deleted",
        "independent conflict winners apply in one reversible transaction");
    fs::create_directories(left/"branch"); write(left/"branch"/"file","initial"); prepare(); apply();
    fs::remove_all(left/"branch"); write(right/"branch"/"file","edited");
    prepare();
    require(find("branch").choice == DirectorySyncChoice::Conflict && plan.files.size() == 1,
        "directory deletion conflicts with a modified descendant as a single subtree");
    find("branch").choice = DirectorySyncChoice::Right; apply();
    require(readFile(left/"branch"/"file") == "edited","keeping modified subtree restores deleted directory");
    // Inject a deterministic failure after both root swaps: state destination has no parent.
    options.statePath = (root/"missing-state-parent"/"baseline.xml").u8string();
    write(left/"a","L"); write(right/"b","R"); prepare();
    const auto aBefore = readFile(right/"updated"),bBefore = readFile(left/"new");
    require(!applyDirectorySync(plan,progress,result) && result.completed.empty() && result.rollbackPath.empty() &&
        !fs::exists(left/"b") && !fs::exists(right/"a") &&
        readFile(right/"updated") == aBefore && readFile(left/"new") == bBefore,
        "failure after both publications restores both full roots automatically");
    options.statePath.clear(); options.mode = DirectorySyncMode::Mirror; prepare();
    progress.cancel = true;
    require(!applyDirectorySync(plan,progress,result) && result.completed.empty() && fs::exists(right/"b"),
        "cancelled transaction publishes neither deletion nor copies");
    progress.cancel = false;
    prepare(); write(right/"after-preview","concurrent file");
    require(!applyDirectorySync(plan,progress,result) && readFile(right/"after-preview") == "concurrent file" &&
        !fs::exists(right/"a"),"whole tree validation rejects additions outside the planned entries");
    options.mode = DirectorySyncMode::TwoWay;
    options.maxEntries = 1;
    require(!prepareDirectorySync(left.u8string(),right.u8string(),options,plan,progress,error),
        "entry budget rejects incomplete snapshots");
    options.maxEntries = 100000;
#ifndef _WIN32
    fs::create_symlink(left/"updated",right/"link");
    require(!prepareDirectorySync(left.u8string(),right.u8string(),options,plan,progress,error),
        "advanced sync does not follow or silently omit symbolic links");
    fs::remove(right/"link");
#endif
    // An unchanged pair can explicitly establish its first common baseline.
    const auto equalLeft = root/"equal-left",equalRight = root/"equal-right";
    fs::create_directories(equalLeft); fs::create_directories(equalRight);
    write(equalLeft/"file","base"); write(equalRight/"file","base");
    options.statePath = (root/"equal-state.xml").u8string();
    require(prepareDirectorySync(equalLeft.u8string(),equalRight.u8string(),options,plan,progress,error) &&
        plan.files.empty() && applyDirectorySync(plan,progress,result),"empty preview establishes persistent common baseline");
    fs::remove(equalRight/"file");
    require(prepareDirectorySync(equalLeft.u8string(),equalRight.u8string(),options,plan,progress,error) &&
        plan.files.size() == 1 && plan.files[0].choice == DirectorySyncChoice::Right &&
        applyDirectorySync(plan,progress,result) && !fs::exists(equalLeft/"file"),
        "restart-independent baseline propagates a right-side deletion");
    options.mode = DirectorySyncMode::Mirror;
    write(equalLeft/"UPPER","case replacement"); write(equalRight/"upper","old casing");
    require(prepareDirectorySync(equalLeft.u8string(),equalRight.u8string(),options,plan,progress,error) &&
        applyDirectorySync(plan,progress,result) && readFile(equalRight/"UPPER") == "case replacement",
        "case-only names never delete newly published replacements on insensitive volumes");
    size_t paths = 0;
    for (const auto &e : fs::directory_iterator(equalRight)) {
        require(e.path().filename() == "UPPER","mirror preserves requested file-name casing"); ++paths;
    }
    require(paths == 1,"case-only mirror leaves one desired path");
    write(equalRight/"from-right","right source"); options.rightToLeft = true;
    require(prepareDirectorySync(equalLeft.u8string(),equalRight.u8string(),options,plan,progress,error) &&
        plan.sourceRoot == fs::canonical(equalLeft).u8string() && plan.files.size() == 1 &&
        plan.files[0].choice == DirectorySyncChoice::Right && applyDirectorySync(plan,progress,result) &&
        readFile(equalLeft/"from-right") == "right source","reverse direction retains stable left/right names and baseline");
    options.rightToLeft = false;
    constexpr size_t largeSize = 24*1024*1024;
    { std::ofstream out(equalLeft/"large",std::ios::binary); const std::string block(65536,'z');
      for (size_t i = 0;i < largeSize/block.size();++i) out.write(block.data(),block.size()); }
    require(prepareDirectorySync(equalLeft.u8string(),equalRight.u8string(),options,plan,progress,error),error);
    {
        DirectorySyncJob job(plan);
        const auto until = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (!job.done() && job.progress.bytes < largeSize+2*1024*1024 && std::chrono::steady_clock::now() < until)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        require(!job.done() && job.progress.bytes >= largeSize+2*1024*1024,"observe active large-file staging after validation");
        job.cancel();
        while (!job.done() && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        require(job.done() && !job.result().error.empty() && job.result().completed.empty() &&
            !fs::exists(equalRight/"large") && readFile(equalRight/"UPPER") == "case replacement",
            "cancellation inside staging leaves complete original tree intact");
    }
}

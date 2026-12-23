// SPDX-License-Identifier: GPL-3.0-only
// Adapted from cxasm/notepad--, revision 13aa4d74 (2026-12-23).
// Copyright: cxasm and Notepad-- contributors; adaptations: NotepadSharp contributors.
#pragma once
#include "DiskDocument.h"
#include "FileStamp.h"
#include "ResourceLimits.h"
#include <functional>
#include <string>
#include <vector>

namespace NddBatch {
using Cancel = std::function<bool()>;
struct Rule { std::string find, replace; };
constexpr size_t MaxRules = 20000;
bool splitKeywords(const std::string &text,std::vector<std::string> &words,std::string &error);
bool validateRules(const std::vector<Rule> &rules,std::string &error);
bool importRules(const std::string &ini,std::vector<Rule> &rules,std::string &error);
bool exportRules(const std::vector<Rule> &rules,std::string &ini,std::string &error);
struct Match { uint64_t begin = 0,end = 0; };
// Rules execute in table order, literally and case-sensitively, as in FindWin.
bool processText(const std::vector<Rule> &rules,const std::string &before,bool replace,
    std::string &after,std::vector<Match> &matches,uint64_t &count,std::string &error,
    const Cancel &cancel = {},size_t textLimit = 8*1024*1024,size_t resultLimit = 100000);
bool processDisk(const std::vector<Rule> &rules,DiskDocument &document,bool replace,
    std::vector<Match> &matches,uint64_t &count,DiskDocument::Progress &progress,std::string &error,
    const ResourceLimits &limits);
enum class Operation { AddPrefix,DeletePrefix,AddSuffix,DeleteSuffix,Lower,Upper,Extension,Encoding };
struct Request {
    std::string directory,filters = "*",value,sourceEncoding;
    Operation operation = Operation::AddPrefix;
    bool recursive = false;
    size_t fileLimit = 16*1024*1024,entryLimit = 20000;
    uint64_t totalLimit = 1024ULL*1024*1024;
};
struct File {
    std::string source,target,encoding,digest,message;
    FileStamp stamp;
    bool ready = false,applied = false;
};
struct Plan {
    Request request;
    std::vector<File> files;
    std::string error;
    bool cancelled = false,limited = false,executed = false;
};
// Rename rules ported from ReNameWin; preserve complete stems and extensionless names.
std::string newName(const std::string &path,Operation operation,const std::string &value);
using Blocked = std::function<bool(const std::string &)>;
Plan preview(const Request &request,const Cancel &cancel = {},const Blocked &blocked = {});
void execute(Plan &plan,const Cancel &cancel = {},const Blocked &blocked = {});
}

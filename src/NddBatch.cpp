// SPDX-License-Identifier: GPL-3.0-only
// Derived from cxasm/notepad-- at 13aa4d74dbb614aca6e2061013ac7f98c0ca5da0:
// src/batchfindreplace.cpp, src/findwin.cpp, src/renamewin.cpp, src/encodeconvert.cpp.
// Original authors: cxasm and Notepad-- contributors.
// Modified 2026-12-23 by NotepadSharp contributors: replace Qt with shared
// text/file kernels; bound resources; add checked previews, cancellation and conflicts.
#include "NddBatch.h"
#include "AtomicFile.h"
#include "FolderSearch.h"
#include "picosha2.h"
#include <unicode/unistr.h>
#include <unicode/uchar.h>
#include <unicode/locid.h>
#include <filesystem>
#include <set>
#include <sstream>
#include <chrono>

namespace NddBatch {
namespace fs = std::filesystem;
namespace {
bool stopped(const Cancel &cancel) { return cancel && cancel(); }
std::string utf8(const icu::UnicodeString &value) { std::string out; value.toUTF8String(out); return out; }
bool validUtf8(const std::string &value,std::string &error) {
    std::string checked; return TextEncoding::encode(value,"UTF-8",checked,error);
}
bool safePath(const std::string &path,const std::string &root) {
    const auto p = fs::u8path(path).lexically_normal(),r = fs::u8path(root).lexically_normal();
    auto pi = p.begin();
    for (auto ri = r.begin();ri != r.end();++ri,++pi) if (pi == p.end() || *pi != *ri) return false;
    // Windows drive names such as D: alone describe a drive-relative path.
    // Start at the full root, then check every actual directory and the file.
    std::error_code ec; fs::path current = p.root_path();
    if (!p.is_absolute() || !fs::is_directory(fs::symlink_status(current,ec)) || ec) return false;
    for (const auto &part : p.relative_path()) {
        current /= part;
        const auto status = fs::symlink_status(current,ec);
        if (ec || fs::is_symlink(status)) return false;
    }
    return fs::is_regular_file(p,ec) && !ec;
}
bool sameNameAlias(const fs::path &source,const fs::path &target) {
    std::error_code ec;
    if (!fs::equivalent(source,target,ec) || ec || source.parent_path() != target.parent_path()) return false;
    for (fs::directory_iterator it(source.parent_path(),ec),end; !ec && it != end;it.increment(ec))
        if (it->path().filename() == target.filename()) return false;
    return !ec;
}
// QSettings IniFormat QStringList: comma separators, quoted fields, backslash escapes.
bool iniList(const std::string &input,std::vector<std::string> &values,std::string &error) {
    bool quoted = false,escape = false,fieldQuoted = false;
    std::string field;
    auto append = [&] {
        if (!fieldQuoted) {
            const auto start = field.find_first_not_of(" \t\r");
            field = start == std::string::npos ? "" : field.substr(start,field.find_last_not_of(" \t\r")-start+1);
        }
        if (field == "@Invalid()") field.clear();
        else if (field.compare(0,2,"@@") == 0) field.erase(0,1);
        else if (field.compare(0,8,"@String(") == 0 && field.back() == ')') field = field.substr(8,field.size()-9);
        values.push_back(field); field.clear(); fieldQuoted = false;
    };
    for (size_t i = 0;i < input.size();++i) {
        const char c = input[i];
        if (escape) {
            escape = false;
            switch (c) {
            case 'n': field += '\n'; break;
            case 'r': field += '\r'; break;
            case 't': field += '\t'; break;
            case '\\': case '"': field += c; break;
            default: error = "规则文件含不支持的 INI 转义。"; return false;
            }
        } else if (c == '\\') escape = true;
        else if (c == '"') {
            if (!quoted && field.find_first_not_of(" \t") == std::string::npos) field.clear();
            quoted = !quoted; fieldQuoted = true;
        }
        else if (c == ',' && !quoted) { append(); if (values.size() > MaxRules) break; }
        else if (!quoted && fieldQuoted && (c == ' ' || c == '\t' || c == '\r')) continue;
        else field += c;
    }
    if (escape || quoted || values.size() > MaxRules) { error = "规则文件引号不完整或规则过多。"; return false; }
    append(); return true;
}
std::string iniValue(std::string value) {
    if (!value.empty() && value[0] == '@') value.insert(value.begin(),'@');
    std::string out = "\"";
    for (const char c : value) switch (c) {
    case '\n': out += "\\n"; break;
    case '\r': out += "\\r"; break;
    case '\t': out += "\\t"; break;
    case '\\': out += "\\\\"; break;
    case '"': out += "\\\""; break;
    default: out += c;
    }
    return out+'"';
}
bool converted(const Request &request,const std::string &bytes,std::string &encoding,
    std::string &output,std::string &error) {
    std::string text;
    if (request.sourceEncoding.empty()) {
        const auto detection = TextEncoding::detect(bytes);
        if (detection.uncertain) { error = "编码检测不确定，请指定源编码后重新预览。"; return false; }
        encoding = detection.encoding;
    } else encoding = request.sourceEncoding;
    if (!TextEncoding::decodeAs(bytes,encoding,text,error)) return false;
    if (!TextEncoding::encode(text,request.value,output,error)) return false;
    if (output.size() > request.fileLimit) { error = "转换结果超过单文件限额。"; return false; }
    return true;
}
}
bool splitKeywords(const std::string &text,std::vector<std::string> &words,std::string &error) {
    words.clear();
    if (text.size() > 4*1024*1024 || !validUtf8(text,error)) { if (error.empty()) error = "关键词超过 4 MiB。"; return false; }
    // BatchFindReplace::tranInputKeyword: replace Unicode whitespace, split, remove empties.
    const auto input = icu::UnicodeString::fromUTF8(text);
    icu::UnicodeString word;
    for (int32_t i = 0;i < input.length();) {
        const auto cp = input.char32At(i); i += U16_LENGTH(cp);
        if (u_isUWhiteSpace(cp)) {
            if (!word.isEmpty()) { words.push_back(utf8(word)); word.remove(); }
        } else word.append(cp);
        if (words.size() > MaxRules) { error = "最多支持 20000 条规则。"; return false; }
    }
    if (!word.isEmpty()) words.push_back(utf8(word));
    if (words.size() > MaxRules) { error = "最多支持 20000 条规则。"; return false; }
    return true;
}
bool validateRules(const std::vector<Rule> &rules,std::string &error) {
    if (rules.empty() || rules.size() > MaxRules) { error = "请填写 1～20000 条规则。"; return false; }
    size_t bytes = 0;
    for (const auto &rule : rules) {
        bytes += rule.find.size()+rule.replace.size();
        if (bytes > 4*1024*1024 || rule.find.empty() || !validUtf8(rule.find,error) || !validUtf8(rule.replace,error)) {
            if (error.empty()) error = "查找词不能为空，规则总文本不能超过 4 MiB。"; return false;
        }
    }
    return true;
}
bool importRules(const std::string &ini,std::vector<Rule> &rules,std::string &error) {
    if (ini.size() > 8*1024*1024 || !validUtf8(ini,error)) { if (error.empty()) error = "规则文件超过 8 MiB。"; return false; }
    std::istringstream stream(ini); std::string line,section;
    std::vector<std::string> find,replace; bool haveFind = false,haveReplace = false;
    while (std::getline(stream,line)) {
        if (line.compare(0,3,"\xef\xbb\xbf") == 0) line.erase(0,3);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line.front() == '[') { section = line; continue; }
        if (section != "[General]" && !section.empty()) continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        auto key = line.substr(0,eq); key.erase(key.find_last_not_of(" \t")+1);
        if (key == "find") { find.clear(); if (!iniList(line.substr(eq+1),find,error)) return false; haveFind = true; }
        else if (key == "replace") { replace.clear(); if (!iniList(line.substr(eq+1),replace,error)) return false; haveReplace = true; }
    }
    if (!haveFind || !haveReplace || find.size() != replace.size()) { error = "规则文件缺少 find/replace 或两列数量不同。"; return false; }
    std::vector<Rule> parsed;
    for (size_t n = 0;n < find.size();++n) parsed.push_back({find[n],replace[n]});
    if (!validateRules(parsed,error)) return false;
    rules = std::move(parsed); return true;
}
bool exportRules(const std::vector<Rule> &rules,std::string &ini,std::string &error) {
    if (!validateRules(rules,error)) return false;
    ini = "[General]\nfind=";
    for (size_t n = 0;n < rules.size();++n) ini += (n ? ", " : "")+iniValue(rules[n].find);
    ini += "\nreplace=";
    for (size_t n = 0;n < rules.size();++n) ini += (n ? ", " : "")+iniValue(rules[n].replace);
    ini += '\n'; return true;
}
bool processText(const std::vector<Rule> &rules,const std::string &before,bool replace,
    std::string &after,std::vector<Match> &matches,uint64_t &count,std::string &error,
    const Cancel &cancel,size_t textLimit,size_t resultLimit) {
    count = 0; matches.clear();
    if (!validateRules(rules,error)) return false;
    if (before.size() > textLimit) { error = "文档超过批量工具的文本限额。"; return false; }
    std::string text = before;
    const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(60);
    for (const auto &rule : rules) {
        if (stopped(cancel)) { error = "批量操作已取消，文档未修改。"; return false; }
        if (replace && rule.find == rule.replace) continue;
        std::string output; size_t position = 0;
        // FindWin::findAtBack/markAtBack advances by keyword length; replaceAtBack
        // replaces literally per rule and uses the result as the next rule's input.
        for (;;) {
            if (stopped(cancel) || std::chrono::steady_clock::now() > deadline) {
                error = "批量操作已取消或达到时间限额，文档未修改。"; return false;
            }
            const auto found = text.find(rule.find,position);
            if (found == std::string::npos) break;
            if (count == resultLimit) { error = "匹配数量超过限额，文档未修改。"; return false; }
            ++count;
            if (!replace) matches.push_back({found,found+rule.find.size()});
            else {
                const auto bytes = found-position+rule.replace.size();
                if (bytes > textLimit-output.size()) { error = "替换结果超过文本限额，文档未修改。"; return false; }
                output.append(text,position,found-position); output += rule.replace;
            }
            position = found+rule.find.size();
        }
        if (replace) {
            if (text.size()-position > textLimit-output.size()) { error = "替换结果超过文本限额，文档未修改。"; return false; }
            output.append(text,position,std::string::npos); text.swap(output);
        }
    }
    if (stopped(cancel)) { error = "批量操作已取消，文档未修改。"; return false; }
    after = std::move(text); return true;
}
bool processDisk(const std::vector<Rule> &rules,DiskDocument &document,bool replace,
    std::vector<Match> &matches,uint64_t &count,DiskDocument::Progress &progress,std::string &error,const ResourceLimits &limits) {
    count = 0; matches.clear();
    if (!validateRules(rules,error)) return false;
    if (document.binary()) { error = "多规则文本操作不适用于二进制文档。"; return false; }
    DiskDocument::SearchOptions options; options.matchCase = true; options.wrap = false;
    options.maxMatches = replace ? limits.searchReplacements : limits.searchResults;
    options.memoryLimit = ResourceLimits::mib(limits.searchMemoryMiB);
    options.growthLimit = ResourceLimits::mib(limits.searchGrowthMiB); options.timeLimit = limits.searchTimeMs;
    const auto originalSize = document.size();
    const auto maxMatches = replace ? static_cast<uint64_t>(limits.searchReplacements) :
        std::min<uint64_t>(limits.searchResults,options.memoryLimit/sizeof(Match));
    const auto deadline = std::chrono::steady_clock::now()+std::chrono::milliseconds(limits.searchTimeMs);
    for (const auto &rule : rules) {
        if (progress.cancel) { error = "批量操作已取消，文档未修改。"; return false; }
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline-std::chrono::steady_clock::now()).count();
        if (remaining < 1) { error = "批量操作达到时间限额，文档未修改。"; return false; }
        options.timeLimit = static_cast<int>(remaining);
        if (replace && rule.find == rule.replace) continue;
        options.maxMatches = maxMatches-count;
        if (replace) {
            uint64_t changed = 0;
            if (!document.replaceText(rule.find,rule.replace,options,changed,progress,error)) return false;
            count += changed;
            if (document.size() > originalSize && document.size()-originalSize > options.growthLimit) {
                error = "批量替换总增长超过设置限额。"; return false;
            }
            document.emptyUndoBuffer();
        } else {
            DiskDocument::SearchResult result;
            if (!document.searchText(rule.find,options,document.contentStart(),result,progress,error,true,options.maxMatches) || result.limited) {
                if (error.empty()) error = "匹配数量超过设置限额。"; return false;
            }
            count += result.matches.size();
            for (const auto &hit : result.matches) matches.push_back({hit.begin,hit.end});
        }
    }
    return !progress.cancel;
}
std::string newName(const std::string &path,Operation operation,const std::string &input) {
    const auto file = fs::u8path(path); const auto name = file.filename().u8string();
    const auto dot = name.find_last_of('.');
    const bool extension = dot != std::string::npos && dot != 0 && dot+1 < name.size();
    std::string stem = extension ? name.substr(0,dot) : name,suffix = extension ? name.substr(dot) : "";
    auto value = input;
    // ReNameWin::getNewName, adapted to preserve multi-dot stems and no-extension files.
    switch (operation) {
    case Operation::AddPrefix: stem = value+stem; break;
    case Operation::DeletePrefix:
        if (stem.compare(0,value.size(),value) != 0 || stem == value) return {};
        stem.erase(0,value.size()); break;
    case Operation::AddSuffix: stem += value; break;
    case Operation::DeleteSuffix:
        if (stem.size() <= value.size() || stem.compare(stem.size()-value.size(),value.size(),value) != 0) return {};
        stem.resize(stem.size()-value.size()); break;
    case Operation::Lower: { auto s = icu::UnicodeString::fromUTF8(stem); s.toLower(icu::Locale::getRoot()); stem = utf8(s); break; }
    case Operation::Upper: { auto s = icu::UnicodeString::fromUTF8(stem); s.toUpper(icu::Locale::getRoot()); stem = utf8(s); break; }
    case Operation::Extension:
        if (!extension) return {};
        if (!value.empty() && value.front() == '.') value.erase(0,1);
        suffix = "."+value; break;
    case Operation::Encoding: return path;
    }
    const auto target = stem+suffix;
    if (target.empty() || target == "." || target == ".." || target.find_first_of("/\\:\0",0,4) != std::string::npos) return {};
    return (file.parent_path()/fs::u8path(target)).u8string();
}
Plan preview(const Request &request,const Cancel &cancel,const Blocked &blocked) {
    Plan plan; plan.request = request;
    if ((request.operation != Operation::Lower && request.operation != Operation::Upper && request.value.empty()) ||
        !validUtf8(request.value,plan.error) || !request.fileLimit || !request.entryLimit ||
        request.value.find_first_of("/\\\0",0,3) != std::string::npos) {
        if (plan.error.empty()) plan.error = "请填写有效的处理规则。"; return plan;
    }
    if (request.operation == Operation::Encoding && (!TextEncoding::supported(request.value) ||
        (!request.sourceEncoding.empty() && !TextEncoding::supported(request.sourceEncoding)))) {
        plan.error = "不支持所选编码。"; return plan;
    }
    std::error_code ec; const auto root = fs::canonical(fs::u8path(request.directory),ec);
    if (ec || !fs::is_directory(root,ec)) { plan.error = "无法读取选择的目录。"; return plan; }
    plan.request.directory = root.u8string();
    fs::recursive_directory_iterator it(root,fs::directory_options::none,ec),end;
    uint64_t total = 0; size_t entries = 0,pathBytes = 0;
    while (!ec && it != end) {
        if (stopped(cancel)) { plan.cancelled = true; break; }
        if (++entries > request.entryLimit) { plan.limited = true; break; }
        const auto entry = *it; const auto status = entry.symlink_status(ec);
        if (ec) break;
        if (fs::is_directory(status) && !request.recursive) it.disable_recursion_pending();
        if (fs::is_regular_file(status) && folderPathMatches(entry.path().filename().u8string(),request.filters)) {
            File row; row.source = entry.path().u8string(); row.target = row.source;
            pathBytes += row.source.size()*2+512;
            if (pathBytes > 8*1024*1024) { plan.limited = true; break; }
            row.stamp = FileStamp::read(row.source);
            std::string bytes,output;
            if (blocked && blocked(row.source)) row.message = "文件已打开，请关闭标签后重新预览。";
            else if (row.stamp.size > request.fileLimit) row.message = "文件超过批处理单文件限额。";
            else if (row.stamp.size > request.totalLimit-total) { plan.limited = true; break; }
            else {
                total += row.stamp.size;
                if (!safePath(row.source,plan.request.directory)) row.message = "路径包含符号链接或已变化。";
                else if (readFileBounded(row.source,request.fileLimit,bytes,row.message)) {
                    row.digest = picosha2::hash256_hex_string(bytes);
                    if (FileStamp::read(row.source) != row.stamp) row.message = "源文件在扫描时发生变化。";
                    else if (request.operation == Operation::Encoding) {
                        if (converted(request,bytes,row.encoding,output,row.message)) {
                            row.ready = output != bytes; if (!row.ready) row.message = "已是目标编码。";
                        }
                    } else {
                        row.target = newName(row.source,request.operation,request.value);
                        if (row.target.empty() || row.target == row.source) row.message = "名称不需修改。";
                        else if ((blocked && blocked(row.target)) || (fs::exists(fs::symlink_status(fs::u8path(row.target),ec)) &&
                            !sameNameAlias(fs::u8path(row.source),fs::u8path(row.target)))) {
                            ec.clear(); row.message = "目标已存在或已打开，不覆盖。";
                        } else { ec.clear(); row.ready = true; }
                    }
                }
            }
            plan.files.push_back(std::move(row));
        }
        it.increment(ec);
    }
    if (ec) plan.error = "目录扫描失败："+ec.message();
    if (plan.limited) plan.error = "目录条目、路径或总读取量超过限额，请缩小范围。";
    // Mark every duplicate target, rather than letting the first file win.
    std::set<std::string> targets,duplicates;
    for (const auto &row : plan.files) if (row.ready && request.operation != Operation::Encoding)
        if (!targets.insert(row.target).second) duplicates.insert(row.target);
    for (auto &row : plan.files) if (duplicates.count(row.target)) { row.ready = false; row.message = "多份文件映射到同一目标。"; }
    return plan;
}
void execute(Plan &plan,const Cancel &cancel,const Blocked &blocked) {
    if (plan.cancelled || plan.limited || !plan.error.empty() || plan.executed) return;
    plan.executed = true;
    for (auto &row : plan.files) {
        if (!row.ready) continue;
        if (stopped(cancel)) { plan.cancelled = true; break; }
        row.ready = false;
        if (blocked && (blocked(row.source) || blocked(row.target))) { row.message = "文件已打开，未修改。"; continue; }
        std::string bytes,error,output,encoding;
        auto unchanged = [&] {
            return !stopped(cancel) && safePath(row.source,plan.request.directory) &&
                FileStamp::read(row.source) == row.stamp &&
                readFileBounded(row.source,plan.request.fileLimit,bytes,error) &&
                picosha2::hash256_hex_string(bytes) == row.digest && FileStamp::read(row.source) == row.stamp;
        };
        if (!unchanged()) { row.message = "源文件在预览后变化或操作取消，未修改。"; continue; }
        if (plan.request.operation == Operation::Encoding) {
            if (converted(plan.request,bytes,encoding,output,error) && !stopped(cancel))
                row.applied = replaceFileChecked(row.source,bytes,output,error);
        } else {
            row.applied = renameFileValidated(row.source,row.target,[&](const std::string &path) {
                std::string checked;
                return !stopped(cancel) && safePath(path,plan.request.directory) &&
                    FileStamp::read(path) == row.stamp &&
                    readFileBounded(path,plan.request.fileLimit,checked,error) &&
                    picosha2::hash256_hex_string(checked) == row.digest &&
                    FileStamp::read(path) == row.stamp;
            },error);
        }
        row.message = row.applied ? "完成" : (error.empty() ? "操作取消或源文件变化，未修改。" : error);
    }
    for (auto &row : plan.files) if (row.ready) { row.ready = false; row.message = "取消后未执行。"; }
    plan.cancelled = plan.cancelled || stopped(cancel);
}
}

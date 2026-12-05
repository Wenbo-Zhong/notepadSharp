#include "FunctionRuleStore.h"
#include "AtomicFile.h"
#include "BundledFunctions.h"
#include "picosha2.h"
#include <pugixml.hpp>
#include <algorithm>
#include <charconv>
#include <map>
#include <set>
#include <sstream>

namespace {
// Pinned ScintillaEditView::_langNameInfoArray order (LangType). Embedded JS
// retains a separate identity from the standalone JavaScript language.
constexpr const char *languages[] = {
    "normal","php","c","cpp","cs","objc","java","rc","html","xml","makefile","pascal","batch","ini",
    "nfo","","asp","sql","vb","javascript.embedded","css","perl","python","lua","tex","fortran","bash",
    "actionscript","nsis","tcl","lisp","scheme","asm","diff","props","postscript","ruby","smalltalk",
    "vhdl","kix","autoit","caml","ada","verilog","matlab","haskell","inno","","cmake","yaml","cobol",
    "gui4cli","d","powershell","r","jsp","coffeescript","json","javascript.js","fortran77","baanc","srec",
    "ihex","tehex","swift","asn1","avs","blitzbasic","purebasic","freebasic","csound","erlang","escript",
    "forth","latex","mmixal","nim","nncrontab","oscript","rebol","registry","rust","spice","txt2tags",
    "visualprolog","typescript","json5","mssql","gdscript","hollywood","go","raku","toml","sas",
    "errorlist","escseq","fcST"
};
std::string identity(const FunctionAssociation &association) {
    return association.languageId >= 0 ? functionLanguageForId(association.languageId) : "udl:"+association.userLanguage;
}
bool safeRelative(const std::string &name) {
    if (name.empty() || name.find('\0') != std::string::npos || name.find('\\') != std::string::npos ||
        name.find(':') != std::string::npos) return false;
    const auto path = std::filesystem::u8path(name);
    if (path.is_absolute() || path.has_root_path()) return false;
    for (const auto &part : path) if (part == ".." || part == ".") return false;
    return path.extension() == ".xml" && path.filename() != "overrideMap.xml";
}
bool readMap(const std::string &directory,std::string &bytes,bool &exists,
    std::vector<FunctionAssociation> &associations,std::string &error,const ResourceLimits &limits) {
    std::error_code ec;
    const auto path = std::filesystem::u8path(directory)/"overrideMap.xml";
    exists = std::filesystem::exists(path,ec);
    if (ec) { error = "无法读取函数列表映射："+ec.message(); return false; }
    return !exists || (readFileBounded(path.u8string(),ResourceLimits::mib(limits.navigationXmlMiB),bytes,error) &&
        parseFunctionAssociations(bytes,associations,error,limits));
}
bool readRule(const std::string &directory,const std::string &file,std::string &xml,
    std::string &error,const ResourceLimits &limits,FunctionParser *parser = nullptr) {
    if (!safeRelative(file)) { error = "函数列表映射中的规则路径无效："+file; return false; }
    auto path = std::filesystem::u8path(directory);
    // Reject links in each component, including dangling links, before bundled fallback.
    std::error_code ec;
    for (const auto &part : std::filesystem::u8path(file)) {
        path /= part;
        const auto status = std::filesystem::symlink_status(path,ec);
        if (ec == std::errc::no_such_file_or_directory) { ec.clear(); break; }
        if (ec) { error = "无法读取函数列表规则："+ec.message(); return false; }
        if (std::filesystem::is_symlink(status)) { error = "函数列表规则不能是符号链接："+file; return false; }
    }
    path = std::filesystem::u8path(directory)/std::filesystem::u8path(file);
    if (std::filesystem::exists(path,ec)) {
        if (!readFileBounded(path.u8string(),ResourceLimits::mib(limits.navigationXmlMiB),xml,error)) return false;
    } else {
        if (ec) { error = ec.message(); return false; }
        xml = bundledFunctionFile(file);
        if (xml.empty()) { error = "函数列表映射引用的规则不存在："+file; return false; }
    }
    FunctionParser checked;
    if (!parseFunctionParser(xml,parser ? *parser : checked,error,limits)) { error = file+"："+error; return false; }
    return true;
}
std::string serialize(const std::vector<FunctionAssociation> &associations) {
    pugi::xml_document document;
    auto map = document.append_child("NotepadPlus").append_child("functionList").append_child("associationMap");
    for (const auto &association : associations) {
        auto node = map.append_child("association"); node.append_attribute("id") = association.file.c_str();
        if (association.languageId >= 0) node.append_attribute("langID") = association.languageId;
        else node.append_attribute("userDefinedLangName") = association.userLanguage.c_str();
    }
    std::ostringstream out; document.save(out); return out.str();
}
bool writableStore(const std::string &directory,bool writable,std::string &error) {
    if (!writable || directory.empty()) { error = "当前函数列表配置只读。"; return false; }
    std::error_code ec; std::filesystem::create_directories(std::filesystem::u8path(directory),ec);
    if (ec) { error = "无法创建函数列表目录："+ec.message(); return false; }
    return true;
}
}
std::string functionLanguageForId(int id) {
    return id >= 0 && id < static_cast<int>(std::size(languages)) ? languages[id] : "";
}
std::string functionLanguageIdentity(const std::string &language) {
    static const std::map<std::string,std::string> aliases = {
        {"null","normal"},{"text","normal"},{"c++","cpp"},{"csharp","cs"},{"c#","cs"},
        {"phpscript","php"},{"hypertext","html"},{"javascript","javascript.js"},{"js","javascript.js"},
        {"ts","typescript"},{"typescriptreact","typescript"},{"f77","fortran77"},{"fortran_free","fortran"},
        {"COBOL","cobol"},{"au3","autoit"},{"as","actionscript"},{"ps","postscript"},{"baan","baanc"},
        {"sh","bash"},{"shell","bash"},{"assembly","asm"},{"nimrod","nim"},{"vbscript","vb"}
    };
    const auto found = aliases.find(language);
    return found == aliases.end() ? language : found->second;
}
std::filesystem::path functionRulePath(const std::string &directory,const std::string &language) {
    std::string key; const char *hex = "0123456789abcdef";
    for (unsigned char c : language) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') key += c;
        else { key += '%'; key += hex[c>>4]; key += hex[c&15]; }
    }
    return std::filesystem::u8path(directory)/(key+".xml");
}
bool parseFunctionAssociations(const std::string &xml,std::vector<FunctionAssociation> &associations,
    std::string &error,const ResourceLimits &limits) {
    if (!validateResourceLimits(limits) || xml.size() > ResourceLimits::mib(limits.navigationXmlMiB)) {
        error = "函数列表映射超过 XML 资源预算；可在设置中调整。"; return false;
    }
    pugi::xml_document document;
    if (xml.find("<!DOCTYPE") != std::string::npos || !document.load_buffer(xml.data(),xml.size())) {
        error = "函数列表映射 XML 无效。"; return false;
    }
    const auto map = document.child("NotepadPlus").child("functionList").child("associationMap");
    if (!map || map.next_sibling("associationMap")) { error = "请选择包含一个 associationMap 的 overrideMap.xml。"; return false; }
    std::vector<FunctionAssociation> result;
    for (auto node : map.children()) {
        if (std::string(node.name()) != "association") { error = "不支持的函数列表映射节点："+std::string(node.name()); return false; }
        FunctionAssociation value; value.file = node.attribute("id").value();
        if (!safeRelative(value.file)) { error = "函数列表映射中的规则路径无效："+value.file; return false; }
        const auto number = node.attribute("langID");
        value.userLanguage = node.attribute("userDefinedLangName").value();
        if (number) {
            const std::string text = number.value();
            const auto parsed = std::from_chars(text.data(),text.data()+text.size(),value.languageId);
            if (text.empty() || parsed.ec != std::errc{} || parsed.ptr != text.data()+text.size()) {
                error = "函数列表映射的原版语言编号无效："+text; return false;
            }
            if (value.languageId < 0 && !value.userLanguage.empty()) value.languageId = -1;
            else if (functionLanguageForId(value.languageId).empty()) {
                error = "函数列表映射的原版语言编号无效："+text; return false;
            } else value.userLanguage.clear(); // Numeric language takes priority in the original.
        } else if (value.userLanguage.empty()) { error = "函数列表映射缺少语言编号或 UDL 名称。"; return false; }
        auto duplicate = std::find_if(result.begin(),result.end(),[&](const auto &a) { return identity(a) == identity(value); });
        if (duplicate == result.end()) result.push_back(std::move(value));
        else if (value.languageId >= 0) *duplicate = std::move(value); // Original native: last wins; UDL: first wins.
    }
    associations = std::move(result); error.clear(); return true;
}
bool loadConfiguredFunctionParser(const std::string &directory,const std::string &language,
    std::shared_ptr<FunctionParser> &parser,std::string &error,const ResourceLimits &limits) {
    std::shared_ptr<FunctionParser> selected;
    if (directory.empty()) { parser.reset(); error.clear(); return true; }
    std::string bytes; bool hasMap = false; std::vector<FunctionAssociation> associations;
    if (!readMap(directory,bytes,hasMap,associations,error,limits)) return false;
    const auto key = functionLanguageIdentity(language);
    const auto match = std::find_if(associations.begin(),associations.end(),[&](const auto &a) { return identity(a) == key; });
    if (match != associations.end()) {
        std::string xml;
        selected = std::make_shared<FunctionParser>();
        if (!readRule(directory,match->file,xml,error,limits,selected.get())) return false;
    } else {
        std::set<std::string> tried;
        for (const auto &name : {key,language}) {
            if (!tried.insert(name).second) continue;
            const auto path = functionRulePath(directory,name);
            std::error_code ec; const auto status = std::filesystem::symlink_status(path,ec);
            if (ec == std::errc::no_such_file_or_directory) continue;
            if (ec) { error = ec.message(); return false; }
            if (std::filesystem::is_symlink(status)) { error = "函数列表规则不能是符号链接。"; return false; }
            if (!std::filesystem::exists(status)) continue;
            selected = std::make_shared<FunctionParser>();
            if (!loadFunctionParser(path.u8string(),*selected,error,limits)) return false;
            break;
        }
    }
    parser = std::move(selected); error.clear(); return true;
}
bool importFunctionAssociations(const std::string &path,const std::string &directory,bool writable,
    std::string &error,const ResourceLimits &limits) {
    if (!writable || directory.empty()) { error = "当前函数列表配置只读。"; return false; }
    std::string bytes; std::vector<FunctionAssociation> associations;
    if (!readFileBounded(path,ResourceLimits::mib(limits.navigationXmlMiB),bytes,error) ||
        !parseFunctionAssociations(bytes,associations,error,limits)) return false;
    std::map<std::string,std::string> rules,files;
    uint64_t total = bytes.size();
    const auto source = std::filesystem::absolute(std::filesystem::u8path(path)).parent_path().u8string();
    for (auto &association : associations) {
        const auto known = files.find(association.file);
        if (known != files.end()) { association.file = known->second; continue; }
        std::string xml;
        if (!readRule(source,association.file,xml,error,limits)) return false;
        const auto stored = "imported-"+picosha2::hash256_hex_string(xml)+".xml";
        if (!rules.count(stored)) {
            total += xml.size();
            if (total > ResourceLimits::mib(limits.navigationXmlMiB)) {
                error = "函数列表映射与规则总量超过 XML 资源预算；可在设置中调整。"; return false;
            }
            rules.emplace(stored,std::move(xml));
        }
        files.emplace(association.file,stored);
        association.file = stored;
    }
    if (!writableStore(directory,writable,error)) return false;
    std::vector<std::filesystem::path> created;
    const auto rollback = [&] { for (const auto &file : created) { std::error_code ec; std::filesystem::remove(file,ec); } };
    for (const auto &[name,xml] : rules) {
        const auto target = std::filesystem::u8path(directory)/name;
        std::error_code ec;
        if (std::filesystem::exists(target,ec)) {
            std::string existing;
            if (ec || !readFileBounded(target.u8string(),ResourceLimits::mib(limits.navigationXmlMiB),existing,error) || existing != xml) {
                if (error.empty()) error = "已存储的函数列表规则内容改变："+name;
                rollback(); return false;
            }
        } else {
            if (ec || !createFileExclusive(target.u8string(),xml,error)) { rollback(); return false; }
            created.push_back(target);
        }
    }
    if (!writeFileAtomic((std::filesystem::u8path(directory)/"overrideMap.xml").u8string(),serialize(associations),error)) {
        rollback(); return false;
    }
    error.clear(); return true;
}
bool setConfiguredFunctionRule(const std::string &directory,const std::string &language,
    const std::string *xml,bool writable,std::string &error,const ResourceLimits &limits) {
    if (!writable || directory.empty() || language.empty()) { error = "当前配置只读或没有活动语言。"; return false; }
    if (xml) { FunctionParser checked; if (!parseFunctionParser(*xml,checked,error,limits)) return false; }
    std::string oldMap; bool hasMap = false; std::vector<FunctionAssociation> associations;
    if (!readMap(directory,oldMap,hasMap,associations,error,limits)) return false;
    const auto key = functionLanguageIdentity(language);
    associations.erase(std::remove_if(associations.begin(),associations.end(),[&](const auto &a) {
        return identity(a) == key;
    }),associations.end());
    if (!writableStore(directory,writable,error)) return false;
    const auto target = functionRulePath(directory,key),mapPath = std::filesystem::u8path(directory)/"overrideMap.xml";
    std::error_code ec; const bool existed = std::filesystem::exists(target,ec); std::string previous;
    if (ec) { error = ec.message(); return false; }
    if (existed && !readFileBounded(target.u8string(),ResourceLimits::mib(limits.navigationXmlMiB),previous,error)) return false;
    std::map<std::filesystem::path,std::string> removals;
    if (!xml) for (const auto &name : {key,language}) {
        const auto path = functionRulePath(directory,name);
        const auto status = std::filesystem::symlink_status(path,ec);
        if (ec == std::errc::no_such_file_or_directory) { ec.clear(); continue; }
        if (ec || (std::filesystem::exists(status) && !std::filesystem::is_regular_file(status))) {
            error = "函数列表覆盖规则不是可删除的普通文件。"; return false;
        }
        if (std::filesystem::exists(status)) {
            std::string bytes;
            if (!readFileBounded(path.u8string(),ResourceLimits::mib(limits.navigationXmlMiB),bytes,error)) return false;
            removals.emplace(path,std::move(bytes));
        }
    }
    if (xml && !writeFileAtomic(target.u8string(),*xml,error)) return false;
    if (hasMap && !replaceFileChecked(mapPath.u8string(),oldMap,serialize(associations),error)) {
        if (xml) {
            std::string rollbackError;
            if (existed) {
                if (!replaceFileChecked(target.u8string(),*xml,previous,rollbackError)) error += "\n恢复函数规则失败："+rollbackError;
            } else std::filesystem::remove(target,ec);
        }
        return false;
    }
    if (!xml) {
        std::vector<std::filesystem::path> removed;
        for (const auto &[path,bytes] : removals) {
            std::filesystem::remove(path,ec);
            if (ec) {
                error = "删除函数规则失败："+ec.message();
                for (const auto &deleted : removed) {
                    std::string rollbackError;
                    if (!createFileExclusive(deleted.u8string(),removals.at(deleted),rollbackError))
                        error += "\n恢复函数规则失败："+rollbackError;
                }
                if (hasMap) {
                    std::string rollbackError;
                    if (!replaceFileChecked(mapPath.u8string(),serialize(associations),oldMap,rollbackError))
                        error += "\n恢复函数映射失败："+rollbackError;
                }
                return false;
            }
            removed.push_back(path);
        }
    }
    error.clear(); return true;
}

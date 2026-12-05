#include "CodeIntelligence.h"
#include "BundledApis.h"
#include "Navigator.h"
#include "TextEncoding.h"
#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <vector>
#include <chrono>
#include <filesystem>
#include <pugixml.hpp>
namespace {
bool identifier(unsigned char c) {
    return c >= 128 || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '$' || c == ':' || c == '.' || c == '!';
}
std::string nameOf(const std::string &signature) {
    auto end = signature.find('(');
    if (end == std::string::npos) return {};
    while (end && (signature[end-1] == ' ' || signature[end-1] == '\t')) --end;
    auto begin = end;
    while (begin && identifier(static_cast<unsigned char>(signature[begin-1]))) --begin;
    return signature.substr(begin,end-begin);
}
std::string callableSymbolName(const DocumentSymbol &symbol) {
    if (symbol.isContainer) return {};
    return symbol.name.find('(') == std::string::npos ? symbol.name : nameOf(symbol.name);
}
std::vector<std::pair<size_t,size_t>> parameters(const std::string &signature,char start = '(',char stop = ')',char separator = ',') {
    const auto open = signature.find(start);
    if (open == std::string::npos) return {};
    std::vector<std::pair<size_t,size_t>> result;
    size_t begin = open + 1; int depth = 0; char quote = 0;
    for (size_t i = begin; i < signature.size(); ++i) {
        char c = signature[i];
        if (quote) {
            if (c == '\\') ++i;
            else if (c == quote) quote = 0;
            continue;
        }
        if (c == '\'' || c == '"') { quote = c; continue; }
        if (c == stop && !depth) {
            if (i > begin) result.push_back({begin,i});
            break;
        } else if (c == '(' || c == '[' || c == '{' || c == '<') ++depth;
        else if (c == ')' || c == ']' || c == '}' || c == '>') --depth;
        else if (c == separator && !depth) { result.push_back({begin,i}); begin = i+1; }
    }
    for (auto &p : result) {
        while (p.first < p.second && (signature[p.first] == ' ' || signature[p.first] == '\t')) ++p.first;
        while (p.second > p.first && (signature[p.second-1] == ' ' || signature[p.second-1] == '\t')) --p.second;
    }
    return result;
}
void fillTip(CallTip &tip,const std::vector<std::string> &signatures,size_t parameter,const ApiDefinitions &api) {
    for (const auto &signature : signatures) {
        CallTip::Overload overload; overload.text = signature;
        const auto params = parameters(signature,api.start,api.stop,api.separator);
        if (parameter < params.size()) {
            overload.highlightStart = params[parameter].first; overload.highlightEnd = params[parameter].second;
        }
        tip.overloads.push_back(std::move(overload));
    }
    tip.select(0);
}
bool balancedSignature(const std::string &signature) {
    const auto open = signature.find('(');
    if (open == std::string::npos) return false;
    int depth = 0; char quote = 0;
    for (size_t i = open; i < signature.size(); ++i) {
        const char c = signature[i];
        if (quote) {
            if (c == '\\') ++i;
            else if (c == quote) quote = 0;
        } else if (c == '\'' || c == '"') quote = c;
        else if (c == '(') ++depth;
        else if (c == ')' && !--depth) return true;
    }
    return false;
}
}
void CallTip::select(int direction) {
    if (overloads.empty()) return;
    if (direction < 0) selected = (selected+overloads.size()-1)%overloads.size();
    if (direction > 0) selected = (selected+1)%overloads.size();
    const auto &overload = overloads[selected];
    const auto prefix = overloads.size() > 1 ?
        std::string("\001 \002 ")+std::to_string(selected+1)+"/"+std::to_string(overloads.size())+"\n" : std::string{};
    text = prefix+overload.text;
    highlightStart = prefix.size()+overload.highlightStart; highlightEnd = prefix.size()+overload.highlightEnd;
}
bool parseApiDefinitions(const std::string &api,ApiDefinitions &definitions,std::string &error,const ResourceLimits &limits) {
    std::string checked;
    if (api.size() > ResourceLimits::mib(limits.completionMemoryMiB) || api.find('\0') != std::string::npos ||
        !TextEncoding::encode(api,"UTF-8",checked,error)) { error = "API 内容超过预算或不是有效 UTF-8。"; return false; }
    ApiDefinitions result;
    const auto first = api.find_first_not_of(" \t\r\n",api.compare(0,3,"\xef\xbb\xbf") == 0 ? 3 : 0);
    if (first != std::string::npos && api[first] == '<') {
        result.ignoreCase = true;
        pugi::xml_document xml;
        if (!xml.load_buffer(api.data(),api.size(),pugi::parse_default & ~pugi::parse_wconv_attribute,pugi::encoding_utf8)) { error = "API XML 无效。"; return false; }
        const auto root = xml.child("NotepadPlus").child("AutoComplete");
        if (!root) { error = "API XML 缺少 NotepadPlus/AutoComplete。"; return false; }
        if (const auto env = root.child("Environment")) {
            const std::string ignore = env.attribute("ignoreCase").as_string("yes");
            if (ignore != "yes" && ignore != "no") { error = "API ignoreCase 必须为 yes/no。"; return false; }
            result.ignoreCase = ignore == "yes";
            for (const auto &field : std::vector<std::pair<const char *,char *>>{
                {"startFunc",&result.start},{"stopFunc",&result.stop},{"paramSeparator",&result.separator},{"terminal",&result.terminal}}) {
                if (const auto value = env.attribute(field.first)) {
                    const std::string token = value.value();
                    if (token.size() != 1 || static_cast<unsigned char>(token[0]) < 32 || static_cast<unsigned char>(token[0]) > 126) {
                        error = "API 环境分隔符必须为单个 ASCII 字符。"; return false;
                    }
                    *field.second = token[0];
                }
            }
            result.additionalWordChars = env.attribute("additionalWordChar").as_string();
            if (result.additionalWordChars.find_first_of(" \t\r\n") != std::string::npos) { error = "API 单词字符不能包含空白。"; return false; }
        }
        uint64_t used = api.size();
        for (const auto node : root.children("KeyWord")) {
            ApiDefinitions::Keyword keyword; keyword.name = node.attribute("name").as_string();
            const std::string function = node.attribute("func").as_string("no");
            if (keyword.name.empty() || keyword.name.find_first_of("\r\n") != std::string::npos || (function != "yes" && function != "no")) {
                error = "API KeyWord 名称或 func 属性无效。"; return false;
            }
            keyword.function = function == "yes";
            for (const auto overload : node.children("Overload")) {
                // The shipped SQL API includes an overload on a non-function
                // keyword. Original completion keeps the word without call tips.
                if (!keyword.function) continue;
                std::string signature = overload.attribute("retVal").as_string();
                if (!signature.empty()) signature += ' ';
                signature += keyword.name; signature += result.start;
                bool firstParam = true;
                for (const auto param : overload.children("Param")) {
                    if (!param.attribute("name")) { error = "API Param 缺少 name。"; return false; }
                    if (!firstParam) { signature += result.separator; signature += ' '; }
                    firstParam = false; signature += param.attribute("name").value();
                }
                signature += result.stop;
                const std::string description = overload.attribute("descr").as_string();
                if (!description.empty()) signature += "\n"+description;
                used += signature.size()+sizeof(std::string);
                if (used > ResourceLimits::mib(limits.completionMemoryMiB)) { error = "API 解析结果超过内存预算。"; return false; }
                keyword.signatures.push_back(std::move(signature));
            }
            if (keyword.function && keyword.signatures.empty()) keyword.signatures.push_back(keyword.name+result.start+result.stop);
            used += keyword.name.size()+sizeof(keyword);
            if (used > ResourceLimits::mib(limits.completionMemoryMiB)) { error = "API 解析结果超过内存预算。"; return false; }
            result.keywords.push_back(std::move(keyword));
        }
    } else {
        std::istringstream in(api); std::string line;
        while (std::getline(in,line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            const auto name = nameOf(line);
            if (name.empty() || !balancedSignature(line)) { error = "API 每行必须是完整函数签名。"; return false; }
            result.keywords.push_back({name,true,{line}});
        }
    }
    definitions = std::move(result); return true;
}
bool validateApiSignatures(const std::string &api,const ResourceLimits &limits) {
    ApiDefinitions result; std::string error; return parseApiDefinitions(api,result,error,limits);
}
CallTip functionCallTip(const std::string &text, size_t caret, const std::string &language, const std::string &api) {
    if (caret > text.size()) return {};
    ApiDefinitions definitions; std::string error;
    if (!parseApiDefinitions(api.empty() ? bundledApi(language) : api,definitions,error)) return {};
    const auto budget = ResourceLimits::mib(ResourceLimits{}.completionMemoryMiB);
    const auto code = documentCode(text,language);
    const auto equalName = [&](std::string a,std::string b) {
        if (definitions.ignoreCase) {
            for (char &c : a) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            for (char &c : b) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return a == b;
    };
    struct Frame { char delimiter; size_t position, parameter = 0; std::string name; };
    std::vector<Frame> stack;
    for (size_t i = 0; i < caret; ++i) {
        const char c = code[i];
        if (c == definitions.start || c == '[' || c == '{') {
            if (stack.size() >= budget/sizeof(Frame)) return {};
            size_t end = i;
            while (end && (code[end-1] == ' ' || code[end-1] == '\t')) --end;
            size_t begin = end;
            while (begin && (identifier(static_cast<unsigned char>(code[begin-1])) ||
                definitions.additionalWordChars.find(code[begin-1]) != std::string::npos)) --begin;
            stack.push_back({c,i,0,c == definitions.start ? code.substr(begin,end-begin) : ""});
        } else if (c == definitions.stop || c == ']' || c == '}') {
            if (!stack.empty()) stack.pop_back();
        } else if (c == definitions.separator && !stack.empty()) ++stack.back().parameter;
        else if (c == definitions.terminal) stack.clear();
    }
    auto frame = std::find_if(stack.rbegin(),stack.rend(),[&](const auto &s) { return s.delimiter == definitions.start && !s.name.empty(); });
    if (frame == stack.rend()) return {};
    std::vector<std::string> signatures; std::set<std::string> seen;
    auto add = [&](const std::string &signature) {
        if (equalName(nameOf(signature),frame->name) && seen.insert(signature).second)
            signatures.push_back(signature);
    };
    for (const auto &symbol : documentSymbols(text,language)) {
        const auto name = callableSymbolName(symbol);
        if (!equalName(name,frame->name)) continue;
        const auto open = code.find('(',symbol.position + name.size());
        if (open == std::string::npos) continue;
        int depth = 1; size_t close = open+1;
        for (; close < code.size() && close-open < budget; ++close) {
            if (code[close] == '(') ++depth;
            else if (code[close] == ')' && !--depth) break;
        }
        if (!depth) {
            auto signature = name + text.substr(open,close-open+1);
            std::replace(signature.begin(),signature.end(),'\n',' ');
            std::replace(signature.begin(),signature.end(),'\r',' ');
            add(signature);
        }
    }
    for (const auto &keyword : definitions.keywords) if (equalName(keyword.name,frame->name))
        for (const auto &signature : keyword.signatures)
            if (seen.insert(signature).second) signatures.push_back(signature);
    if (signatures.empty()) return {};
    CallTip tip; tip.position = frame->position;
    fillTip(tip,signatures,frame->parameter,definitions);
    return tip;
}

bool documentWordCandidates(const TextEncoding::ByteReader &read,uint64_t size,
    const std::string &prefix,const std::string &keywords,const ResourceLimits &limits,
    DiskDocument::Progress &progress,std::vector<std::string> &candidates,std::string &error,
    const CompletionSettings &settings,const std::string &api) {
    const auto budget = ResourceLimits::mib(limits.completionMemoryMiB);
    const auto deadline = std::chrono::steady_clock::now()+std::chrono::milliseconds(limits.completionTimeMs);
    std::set<std::string> words; uint64_t used = 0; std::string token; bool discarded = false;
    ApiDefinitions definitions;
    if (!parseApiDefinitions(api,definitions,error,limits)) return false;
    const bool ignoreCase = settings.ignoreCase || definitions.ignoreCase;
    auto folded = [&](std::string text) {
        if (ignoreCase) for (char &c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    };
    const auto wanted = folded(prefix);
    auto matches = [&](const std::string &token) { return folded(token.substr(0,prefix.size())) == wanted; };
    auto isWord = [&](unsigned char c) { return c >= 128 || std::isalnum(c) || c == '_' ||
        definitions.additionalWordChars.find(static_cast<char>(c)) != std::string::npos; };
    auto flush = [&] {
        if (!discarded && token.size() > prefix.size() && matches(token) && !words.count(token)) {
            const auto bytes = token.size()+sizeof(std::string)*3+64;
            if (bytes > budget-used) throw std::runtime_error("全文补全候选超过内存预算。");
            used += bytes; words.insert(token);
        }
        token.clear(); discarded = false;
    };
    auto add = [&](unsigned char c) {
        if (!isWord(c)) { flush(); return; }
        if (discarded) return;
        if (token.size() >= prefix.size() && !matches(token)) {
            token.clear(); discarded = true; return;
        }
        if (token.size() >= budget-used) throw std::runtime_error("全文补全单词超过内存预算。");
        token += static_cast<char>(c);
    };
    try {
        progress.bytes = 0;
        for (uint64_t pos = 0;settings.mode != 1 && pos < size;) {
            if (progress.cancel) throw std::runtime_error("已取消全文补全。");
            if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("全文补全超过时间预算。");
            const auto count = static_cast<size_t>(std::min<uint64_t>(65536,size-pos)); std::string block;
            if (!read(pos,count,block,error) || block.size() != count) throw std::runtime_error(error.empty() ? "全文补全读取不完整。" : error);
            for (unsigned char c : block) add(c);
            pos += count; progress.bytes = pos;
        }
        flush();
        if (settings.mode != 2) {
            for (unsigned char c : keywords) add(c); flush();
            for (const auto &keyword : definitions.keywords) {
                token = keyword.name; flush();
            }
        }
        std::vector<std::string> result(words.begin(),words.end()); candidates = std::move(result); return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}

bool functionCallTip(const DiskDocument &document,const StreamArtifacts::PrintSnapshot &text,
    uint64_t caret,const std::string &language,const std::string &api,const ResourceLimits &limits,
    DiskDocument::Progress &progress,CallTip &tip,std::string &error) {
    if (caret > text.size()) { error = "调用提示位置超出文档。"; return false; }
    ApiDefinitions definitions;
    if (!parseApiDefinitions(api.empty() ? bundledApi(language) : api,definitions,error,limits)) return false;
    struct Frame { unsigned char delimiter; uint64_t position,parameter = 0; std::string name; };
    std::vector<Frame> stack; std::string name; bool space = false; uint64_t used = 0;
    const auto budget = ResourceLimits::mib(limits.completionMemoryMiB);
    const auto deadline = std::chrono::steady_clock::now()+std::chrono::milliseconds(limits.completionTimeMs);
    const TextEncoding::ByteReader reader = [&](uint64_t pos,size_t n,std::string &bytes,std::string &e) { return text.read(pos,n,bytes,e); };
    if (!visitDocumentCode(reader,caret,language,[&](uint64_t pos,unsigned char c) {
        if (c == definitions.start || c == '[' || c == '{') {
            const auto cost = sizeof(Frame)+(c == definitions.start ? name.size() : 0);
            if (cost > budget-used) throw std::runtime_error("调用提示嵌套超过内存预算。");
            stack.push_back({c,pos,0,c == definitions.start ? name : ""}); used += cost; name.clear(); space = false;
        } else if (c == definitions.stop || c == ']' || c == '}') {
            if (!stack.empty()) { used -= sizeof(Frame)+stack.back().name.size(); stack.pop_back(); }
            name.clear(); space = false;
        } else if (c == definitions.separator) {
            if (!stack.empty()) ++stack.back().parameter; name.clear(); space = false;
        } else if (c == definitions.terminal) {
            stack.clear(); used = 0; name.clear(); space = false;
        } else if (identifier(c) || definitions.additionalWordChars.find(static_cast<char>(c)) != std::string::npos) {
            if (space) name.clear(); space = false;
            if (name.size() >= budget-used) throw std::runtime_error("调用名称超过内存预算。");
            name += static_cast<char>(c);
        } else if (c == ' ' || c == '\t') space = true;
        else { name.clear(); space = false; }
    },progress,limits,error)) return false;
    const auto frame = std::find_if(stack.rbegin(),stack.rend(),[&](const auto &f) { return f.delimiter == definitions.start && !f.name.empty(); });
    if (frame == stack.rend()) { tip = {}; return true; }
    const auto wanted = *frame; stack.clear();
    std::set<std::string> seen; std::vector<std::string> signatures; used = 0;
    auto add = [&](std::string signature) {
        if (nameOf(signature) != wanted.name || seen.count(signature)) return;
        const auto cost = 2*signature.size()+sizeof(std::string)*4+64;
        if (cost > budget-used) throw std::runtime_error("调用提示签名超过内存预算。");
        used += cost; seen.insert(signature); signatures.push_back(std::move(signature));
    };
    try {
        auto navigationLimits = limits;
        navigationLimits.navigationTimeMs = std::min(limits.navigationTimeMs,limits.completionTimeMs);
        const auto symbols = parseDocumentSymbols(document,language,progress,nullptr,navigationLimits);
        if (!symbols.error.empty()) { error = symbols.error; return false; }
        for (const auto &symbol : symbols.symbols) {
            const auto name = callableSymbolName(symbol);
            if (name != wanted.name) continue;
            if (progress.cancel || std::chrono::steady_clock::now() > deadline) throw std::runtime_error("调用提示已取消或超过时间预算。");
            uint64_t begin = 0;
            if (!text.utf8Position(symbol.position,begin,progress,error)) return false;
            // Read a bounded declaration window; full-document symbol lookup has no distance limit.
            std::string declaration; size_t open = std::string::npos,end = 0;
            const auto maximum = std::min<uint64_t>((budget-used)/3,text.size()-begin);
            uint64_t count = std::min<uint64_t>(4096,maximum);
            for (;;) {
                if (!text.window(begin,static_cast<size_t>(count),declaration,error)) return false;
                const auto code = documentCode(declaration,language);
                open = code.find('(',name.size());
                int depth = open == std::string::npos ? 0 : 1; end = open == std::string::npos ? 0 : open+1;
                for (;open != std::string::npos && end < code.size();++end) {
                    if (code[end] == '(') ++depth;
                    else if (code[end] == ')' && !--depth) break;
                }
                if (open != std::string::npos && !depth) break;
                if (count == maximum) throw std::runtime_error("函数签名超过调用提示内存预算或不完整。");
                count = std::min<uint64_t>(count*2,maximum);
            }
            auto signature = name+declaration.substr(open,end-open+1);
            std::replace(signature.begin(),signature.end(),'\n',' ');
            std::replace(signature.begin(),signature.end(),'\r',' '); add(std::move(signature));
        }
        auto equalName = [&](std::string a,std::string b) {
            if (definitions.ignoreCase) {
                for (char &c : a) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                for (char &c : b) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return a == b;
        };
        for (const auto &keyword : definitions.keywords) if (equalName(keyword.name,wanted.name))
            for (const auto &signature : keyword.signatures) {
                if (seen.insert(signature).second) {
                    const auto cost = 2*signature.size()+sizeof(std::string)*4+64;
                    if (cost > budget-used) throw std::runtime_error("API 重载超过调用提示预算。");
                    used += cost; signatures.push_back(signature);
                }
            }
        CallTip result; result.position = static_cast<size_t>(wanted.position);
        fillTip(result,signatures,wanted.parameter,definitions);
        tip = std::move(result); return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}

CompletionJob::CompletionJob(std::unique_ptr<DiskDocument> document,uint64_t caret,uint64_t begin,
    std::string prefix,std::string keywords,std::string language,std::string api,
    bool callTip,bool automatic,ResourceLimits limits,CompletionSettings settings) {
    worker_ = std::thread([this,document=std::move(document),caret,begin,prefix=std::move(prefix),
        keywords=std::move(keywords),language=std::move(language),api=std::move(api),callTip,automatic,limits,settings] {
        try {
            const auto text = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
            uint64_t position = 0;
            if (text && text->utf8Position(caret,position,progress,error) &&
                text->utf8Position(begin,pageBegin,progress,error)) {
                bool ok = true;
                if (callTip && (!automatic || settings.callTips)) ok = functionCallTip(*document,*text,position,language,api,limits,progress,tip,error);
                if (ok && !prefix.empty() && (!callTip || (automatic && tip.text.empty())))
                    documentWordCandidates([&](uint64_t p,size_t n,std::string &bytes,std::string &e) {
                        return text->read(p,n,bytes,e);
                    },text->size(),prefix,keywords,limits,progress,candidates,error,settings,api);
            }
        } catch (const std::exception &e) { error = e.what(); }
        done_ = true;
    });
}
OrdinaryCompletionCapture::OrdinaryCompletionCapture(uint64_t length,const std::string &suffix,std::string &error) : size(length) {
    namespace fs = std::filesystem;
    static std::atomic<uint64_t> serial{0};
    std::error_code ec;
    const auto root = fs::temp_directory_path(ec);
    if (ec) { error = ec.message(); return; }
    for (int attempt = 0;attempt < 20;++attempt) {
        const auto directory = root/("notepadsharp-completion-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+
            "-"+std::to_string(++serial));
        if (!fs::create_directory(directory,ec)) { ec.clear(); continue; }
        directory_ = directory.u8string(); path_ = (directory/("document"+suffix)).u8string();
        output_.open(fs::u8path(path_),std::ios::binary);
        if (!output_) error = "无法创建全文补全快照。";
        return;
    }
    error = "无法创建全文补全临时目录。";
}
OrdinaryCompletionCapture::~OrdinaryCompletionCapture() {
    output_.close();
    if (!directory_.empty()) { std::error_code ec; std::filesystem::remove_all(std::filesystem::u8path(directory_),ec); }
}
bool OrdinaryCompletionCapture::append(const std::string &bytes,std::string &error) {
    if (bytes.size() > size-captured || !output_.write(bytes.data(),bytes.size())) { error = "全文补全快照写入失败。"; return false; }
    captured += bytes.size(); return true;
}
std::unique_ptr<DiskDocument> OrdinaryCompletionCapture::finish(DiskDocument::Progress &progress,std::string &error) {
    output_.close();
    if (captured != size || !output_) { error = "全文补全快照不完整。"; return {}; }
    return DiskDocument::open(path_,directory_,progress,error);
}
CompletionJob::~CompletionJob() {
    progress.cancel = true;
    if (worker_.joinable()) worker_.join();
}

#pragma once
#include "DiskDocument.h"
#include "ResourceLimits.h"
#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

struct DocumentSymbol {
    std::string name;
    uint64_t position = 0;
    uint64_t line = 0; // zero-based; position is in the input's original encoding
    std::string container;
    bool isContainer = false;
    uint64_t parserOrder = 0; // Export groups follow parser discovery; UI coordinates stay source ordered.
};
struct FunctionRule {
    std::string expression;
    std::vector<std::string> names, classes;
    unsigned capture = 0; // Built-in rules use a capture; XML rules use name-expression chains.
};
struct FunctionClassRule {
    std::string expression, open, close;
    std::vector<std::string> names;
    std::vector<FunctionRule> functions;
};
struct FunctionParser {
    std::string id, displayName, comments;
    std::vector<FunctionRule> functions;
    std::vector<FunctionClassRule> classes;
    bool originalRegex = false; // Original XML searches ignore case and skip empty matches.
};
// Notepad++ functionList XML: parser, commentExpr, classRange, delimiter expressions,
// functionName/className expression chains. Invalid imports leave the previous parser intact.
bool loadFunctionParser(const std::string &path,FunctionParser &parser,std::string &error,const ResourceLimits &limits = {});
bool parseFunctionParser(const std::string &xml,FunctionParser &parser,std::string &error,const ResourceLimits &limits = {});
struct NavigationResult {
    std::vector<DocumentSymbol> symbols;
    std::string error;
    bool cancelled = false;
};
NavigationResult parseDocumentSymbols(const std::string &text,const std::string &language,
    const FunctionParser *parser = nullptr,const ResourceLimits &limits = {},
    const std::atomic<bool> *cancel = nullptr);
NavigationResult parseDocumentSymbols(const DiskDocument &document,const std::string &language,
    DiskDocument::Progress &progress,const FunctionParser *parser = nullptr,const ResourceLimits &limits = {});
// Worker owns an immutable ordinary/disk snapshot. Results become readable only after done().
class NavigationJob {
    std::thread worker_;
    std::atomic<bool> done_{false};
    NavigationResult result_;
public:
    DiskDocument::Progress progress;
    NavigationJob(std::string text,std::string language,std::shared_ptr<const FunctionParser> parser,
        ResourceLimits limits = {});
    NavigationJob(std::unique_ptr<DiskDocument> document,std::string language,
        std::shared_ptr<const FunctionParser> parser,ResourceLimits limits = {});
    ~NavigationJob();
    bool done() const { return done_; }
    void cancel() { progress.cancel = true; }
    const NavigationResult &result() const { return result_; }
};
// Lightweight syntax navigator, not a compiler or language server.
std::vector<DocumentSymbol> documentSymbols(const std::string &text, const std::string &language);
std::string serializeFunctionList(const std::string &filename,const std::vector<DocumentSymbol> &symbols);
std::string documentCode(const std::string &text, const std::string &language);
// Visits masked UTF-8 bytes in order, preserving offsets and lexer state across blocks.
bool visitDocumentCode(const TextEncoding::ByteReader &read,uint64_t size,const std::string &language,
    const std::function<void(uint64_t,unsigned char)> &visit,DiskDocument::Progress &progress,
    const ResourceLimits &limits,std::string &error);
// Several source languages share Lexilla's cpp lexer. Keep navigation language separate.
std::string navigationLanguage(const std::string &path,const std::string &lexer,const std::string &custom = {});

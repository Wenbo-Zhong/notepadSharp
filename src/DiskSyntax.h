#pragma once
#include "StreamArtifacts.h"
#include "CustomLanguages.h"
#include <array>
namespace Scintilla { class ILexer5; }

struct SyntaxConfiguration {
    std::string lexer = "null";
    std::array<std::string,9> keywords{};
    std::vector<std::pair<std::string,std::string>> properties{{"fold","1"}};
    std::shared_ptr<const CustomLanguage> custom;
    int tabWidth = 4;
};
void configureSyntaxSubstyles(Scintilla::ILexer5 *lexer,const SyntaxConfiguration &configuration);
struct SyntaxSubstyleGroup {
    std::string language;
    int base,first,count;
};
std::vector<SyntaxSubstyleGroup> syntaxSubstyleGroups(const SyntaxConfiguration &configuration);

// Immutable full-document styles and fold records, with bounded disk caches.
// Creation never publishes partial results. The retained source pins exact bytes.
class DiskSyntax {
public:
    struct Options {
        uint64_t maxStorageBytes = uint64_t{8}*1024*1024*1024;
        uint64_t maxLines = 64000000;
        size_t maxTokenBytes = 1024*1024;
        UdlLimits udl;
    };
    static std::shared_ptr<DiskSyntax> create(std::shared_ptr<const StreamArtifacts::PrintSnapshot> source,
        const SyntaxConfiguration &configuration,const Options &options,
        DiskDocument::Progress &progress,std::string &error,
        const std::shared_ptr<DiskSyntax> &previous = {});
    ~DiskSyntax();
    uint64_t size() const;
    uint64_t lineCount() const;
    uint64_t restartPosition() const;
    uint64_t analysedEnd() const;
    uint64_t indexedBytes() const;
    const std::shared_ptr<const StreamArtifacts::PrintSnapshot> &source() const;
    bool styles(uint64_t begin,size_t count,std::string &styles,std::string &error) const;
    bool line(uint64_t number,uint64_t &begin,uint64_t &end,int &level,std::string &error) const;
    bool lineFromPosition(uint64_t position,uint64_t &number,std::string &error) const;
    // Header navigation and complete collapsed interval, both in UTF-8 offsets.
    bool foldRange(uint64_t line,uint64_t &begin,uint64_t &end,std::string &error,DiskDocument::Progress *progress = nullptr) const;
    bool nextHeader(uint64_t position,bool backwards,uint64_t &line,std::string &error,DiskDocument::Progress *progress = nullptr) const;
private:
    struct Storage;
    std::unique_ptr<Storage> storage_;
    explicit DiskSyntax(std::unique_ptr<Storage> storage);
};

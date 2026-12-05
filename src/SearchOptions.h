#pragma once
#include "App.h"
#include <memory>
#include <functional>
struct RegexState;
struct PreparedSearch {
    std::string find, replace;
    int flags = 0;
    bool regex = false;
    // Batch operations suppress an empty match immediately after a nonempty match.
    bool allowEmptyAfterMatch = true;
    std::shared_ptr<RegexState> engine;
    bool cached = false;
    int cachedDoc = 0;
    std::string document;
};
bool prepareSearch(const FindRequest &request, PreparedSearch &query, std::string &error,
                   bool replacement = false);

intptr_t searchInTarget(Host &host, int doc, PreparedSearch &query);
intptr_t replaceInTarget(Host &host, int doc, PreparedSearch &query);

intptr_t advanceSearchPosition(Host &host, int doc, intptr_t position, bool forward = true);

struct TextMatch {
    size_t start = 0, end = 0;
    std::string replacement;
};
struct TextSearchBudget {
    size_t memoryBytes = 512ULL*1024*1024;
    int timeMs = 60000;
    size_t begin = 0, end = SIZE_MAX;
    // Only search-result previews may retain a clearly labelled incomplete list.
    // Replacements and callers without this flag receive no partial matches.
    bool *limited = nullptr;
    bool sequentialReplacement = false;
    // Restrict accepted results without narrowing regex context or counting
    // rejected matches against the result budget.
    std::function<bool(size_t,size_t)> acceptMatch;
};
// Worker-safe snapshot search. Uses the same Boost/ICU regex engine and formatting as editor search.
bool scanSearchText(const FindRequest &request, const std::string &text, std::vector<TextMatch> &matches,
                    std::string &error, size_t limit = SIZE_MAX,
                    const std::function<bool()> &cancelled = {}, const TextSearchBudget &budget = {});

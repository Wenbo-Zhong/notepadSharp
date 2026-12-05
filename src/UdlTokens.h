#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace Udl {
// Each outer entry is a paired branch; ((a b)) gives alternatives within it.
inline bool groups(const std::string &text,std::vector<std::vector<std::string>> &out) {
    out.clear(); size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && text[i] == ' ') ++i;
        if (i == text.size()) break;
        if (text.compare(i,2,"((") == 0) {
            const auto end = text.find("))",i+2);
            if (end == std::string::npos) return false;
            std::vector<std::string> alternatives;
            size_t begin = i+2;
            while (begin < end) {
                while (begin < end && text[begin] == ' ') ++begin;
                if (begin == end) break;
                auto next = text.find(' ',begin); next = std::min(next,end);
                const auto s = text.substr(begin,next-begin);
                if (s.find("((") != std::string::npos) return false;
                if (s == "EOL") alternatives.insert(alternatives.end(),{"\r\n","\n","\r"});
                else alternatives.push_back(s);
                begin = next;
            }
            if (alternatives.empty()) return false;
            out.push_back(std::move(alternatives)); i = end+2;
            if (i < text.size() && text[i] != ' ') return false;
        } else {
            const auto end = text.find(' ',i);
            out.push_back({text.substr(i,end == std::string::npos ? end : end-i)});
            i = end == std::string::npos ? text.size() : end;
        }
    }
    return true;
}
inline std::vector<std::string> tokens(const std::string &text) {
    std::vector<std::vector<std::string>> groups_; groups(text,groups_);
    std::vector<std::string> out;
    for (const auto &g : groups_) out.insert(out.end(),g.begin(),g.end());
    std::stable_sort(out.begin(),out.end(),[](const auto &a,const auto &b) { return a.size() > b.size(); });
    return out;
}
// Double quotes allow newline whitespace; single quotes allow spaces/tabs only.
inline bool backwardTokens(const std::string &text,std::vector<std::string> &out) {
    out.clear(); size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && text[i] == ' ') ++i;
        if (i == text.size()) break;
        std::string token;
        if (text[i] == '"' || text[i] == '\'') {
            const char quote = text[i++], gap = quote == '"' ? '\v' : '\b';
            bool pending = false;
            while (i < text.size() && text[i] != quote) {
                if (text[i] == ' ') pending = !token.empty();
                else {
                    if (pending) token += gap;
                    token += text[i]; pending = false;
                }
                ++i;
            }
            if (i == text.size() || token.empty()) return false;
            ++i; if (i < text.size() && text[i] != ' ') return false;
        } else {
            const auto end = text.find(' ',i);
            token = text.substr(i,end == std::string::npos ? end : end-i);
            i = end == std::string::npos ? text.size() : end;
        }
        out.push_back(std::move(token));
    }
    std::stable_sort(out.begin(),out.end(),[](const auto &a,const auto &b) { return a.size() > b.size(); });
    return true;
}
inline int keywordStyle(int group) { return group < 2 ? 2+group : 5+group; }
inline int delimiterStyle(int group) { return group == 0 ? 4 : 12+group; }
inline constexpr uint32_t allMask = 0x7ffffff, commentFoldersMask = 0xe00000;
}

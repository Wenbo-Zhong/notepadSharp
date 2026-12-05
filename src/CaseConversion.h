#pragma once
#include "App.h"
#include <unicode/uchar.h>
#include <unicode/utf8.h>
#include <random>

inline bool selectionCaseCommand(Command c) {
    return c == CmdUpperCase || c == CmdLowerCase ||
        (c >= CmdProperCaseForce && c <= CmdRandomCase);
}
// One scalar of lookahead preserves the original sentence/quote rules across
// stream chunks. Simple Unicode mappings never expand a letter into a word.
class CaseConversion {
    Command command_;
    uint32_t previous_ = 0, beforePrevious_ = 0;
    bool first_ = true, sentence_ = true, cr_ = false, lf_ = false;
    std::mt19937 random_{std::random_device{}()};
public:
    explicit CaseConversion(Command c) : command_(c) {}
    uint32_t map(uint32_t cp,uint32_t next = 0) {
        auto mapped = cp;
        const bool alpha = u_isalpha(cp);
        if (command_ == CmdUpperCase) mapped = u_toupper(cp);
        else if (command_ == CmdLowerCase) mapped = u_tolower(cp);
        else if (command_ == CmdInvertCase) mapped = u_islower(cp) ? u_toupper(cp) : u_tolower(cp);
        else if (command_ == CmdRandomCase && alpha) mapped = (random_()&1) ? u_toupper(cp) : u_tolower(cp);
        else if ((command_ == CmdProperCaseForce || command_ == CmdProperCaseBlend) && alpha) {
            const bool quote = previous_ == '\'' || previous_ == 0x2018 || previous_ == 0x2019;
            if ((first_ || !u_isalnum(previous_)) && !(quote && u_isalnum(beforePrevious_))) mapped = u_toupper(cp);
            else if (command_ == CmdProperCaseForce) mapped = u_tolower(cp);
        } else if (command_ == CmdSentenceCaseForce || command_ == CmdSentenceCaseBlend) {
            if (alpha) {
                if (sentence_) { mapped = u_toupper(cp); sentence_ = false; }
                else if (command_ == CmdSentenceCaseForce) mapped = u_tolower(cp);
                cr_ = lf_ = false;
                if (mapped == 'i' && (u_isUWhiteSpace(previous_) || previous_ == '(' || previous_ == '"') &&
                    (u_isUWhiteSpace(next) || next == '\'')) mapped = 'I';
            } else if (cp == '.' || cp == '!' || cp == '?') sentence_ = next && !u_isalnum(next);
            else if (cp == '\r') { if (cr_) sentence_ = true; cr_ = true; }
            else if (cp == '\n') { if (lf_) sentence_ = true; lf_ = true; }
        }
        beforePrevious_ = previous_; previous_ = mapped; first_ = false;
        return mapped;
    }
};
inline std::string convertSelectionCase(const std::string &input,Command command) {
    CaseConversion conversion(command); std::string result;
    for (int32_t i = 0,n = static_cast<int32_t>(input.size());i < n;) {
        UChar32 cp,next = 0; U8_NEXT(input.data(),i,n,cp);
        auto look = i; if (look < n) U8_NEXT(input.data(),look,n,next);
        if (cp < 0) { result += input[i-1]; continue; }
        uint8_t bytes[4]; int32_t length = 0;
        U8_APPEND_UNSAFE(bytes,length,conversion.map(cp,next));
        result.append(reinterpret_cast<char *>(bytes),length);
    }
    return result;
}

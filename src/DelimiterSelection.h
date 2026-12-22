#pragma once
#include <cstdint>

struct DelimiterSelection {
    uint64_t anchor = 0,caret = 0;
    bool found = false;
    // Bytes after the decoded UTF-8 position of the source character.
    uint64_t anchorByte = 0,caretByte = 0;
};

// Cursor units have cp/begin/end in their source's coordinates. Chunk sizes
// bound memory, never the searched range. Publish only after both ends exist.
template<class Cursor>
DelimiterSelection selectDelimitedText(Cursor &text,uint64_t click,uint32_t left,uint32_t right,bool entire) {
    DelimiterSelection result;
    if (click < text.first() || click >= text.end()) return result;
    const auto begin = entire ? text.first() : text.lineStart(click);
    const auto end = entire ? text.end() : text.afterLine(click);
    // The original constructs its search string from a NUL-terminated buffer.
    // In particular, a completed pair after the first NUL must not be selected.
    for (auto p = begin;p <= click;) {
        const auto unit = text.at(p);
        if (!unit.cp) return result;
        p = unit.end;
    }
    auto at = text.at(click);
    const auto clickedBegin = at.begin;
    uint64_t anchor = 0;
    bool found = false;
    uint64_t nested = 0;
    for (;;) {
        const bool escaped = left == right && left == '"' && at.begin > begin &&
            text.before(at.begin).cp == '\\';
        if (at.cp == left && !escaped) {
            if (!nested) { anchor = at.end; found = true; break; }
            --nested;
        } else if (left != right && at.cp == right && at.begin != clickedBegin) ++nested;
        if (at.begin <= begin) break;
        at = text.before(at.begin);
    }
    if (!found) return result;
    if (left == right) {
        at = text.at(click);
        while (at.begin < end) {
            if (!at.cp) break;
            const bool escaped = right == '"' && at.begin > begin && text.before(at.begin).cp == '\\';
            if (at.cp == right && !escaped) {
                return {anchor,at.begin,true};
            }
            if (at.end >= end) break;
            at = text.at(at.end);
        }
    } else {
        nested = 1;
        auto p = anchor;
        while (p < end) {
            at = text.at(p);
            if (!at.cp) break;
            if (at.cp == left) ++nested;
            else if (at.cp == right && !--nested) {
                // The nearest opener may be unmatched; no enclosing completed
                // pair can contain it without first closing this pair.
                if (at.begin >= click) return {anchor,at.begin,true};
                break;
            }
            p = at.end;
        }
    }
    return result;
}

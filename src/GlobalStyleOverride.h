#pragma once
#include "Settings.h"

inline LanguageStyle globalOverrideStyle(LanguageStyle style,const EditorSettings &settings) {
    const LanguageStyle *global = nullptr;
    for (const auto &candidate : settings.styles)
        if (candidate.lexer == "*" && candidate.name == "Global override") { global = &candidate; break; }
    if (!global) return style;
    const auto colour = [&](bool enabled,int flag,int &target,int source) {
        if (!enabled) return;
        if (global->colorStyle & flag) { style.colorStyle |= flag; target = source; }
        else if (style.style == 32) style.colorStyle |= flag;
        else style.colorStyle &= ~flag;
    };
    colour(settings.overrideForeground,1,style.foreground,global->foreground);
    colour(settings.overrideBackground,2,style.background,global->background);
    if (settings.overrideFont && !global->fontName.empty()) style.fontName = global->fontName;
    if (settings.overrideFontSize && global->fontSize > 0) style.fontSize = global->fontSize;
    if (!global->inheritFontStyle) {
        int mask = style.inheritFontStyle ? -1 : (style.bold ? 1 : 0)|(style.italic ? 2 : 0)|(style.underline ? 4 : 0);
        for (const auto &entry : {std::pair<bool,std::pair<bool,int>>{settings.overrideBold,{global->bold,1}},
            {settings.overrideItalic,{global->italic,2}},{settings.overrideUnderline,{global->underline,4}}}) {
            if (entry.first) mask = entry.second.first ? mask|entry.second.second : mask&~entry.second.second;
        }
        style.inheritFontStyle = mask == -1;
        style.bold = mask&1; style.italic = mask&2; style.underline = mask&4;
    }
    return style;
}

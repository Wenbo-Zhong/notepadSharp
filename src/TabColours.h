#pragma once
#include "Settings.h"
#include <algorithm>

namespace TabColours {
// Keep palette identity separate from custom RGB so a saved tab follows its theme.
constexpr int paletteBase = 0x1000000;
constexpr int palette(int index) { return paletteBase+index; }
constexpr bool valid(int value) { return value >= -1 && value < paletteBase+5; }
constexpr bool isPalette(int value) { return value >= paletteBase && value < paletteBase+5; }

struct Hls { int h = 160,l = 0,s = 0; };
inline Hls hls(int rgb) {
    const int r = (rgb>>16)&255,g = (rgb>>8)&255,b = rgb&255;
    const int hi = std::max({r,g,b}),lo = std::min({r,g,b}),sum = hi+lo,delta = hi-lo;
    Hls result; result.l = (sum*240+255)/510;
    if (delta) {
        const int divisor = result.l <= 120 ? sum : 510-sum;
        result.s = (delta*240+divisor/2)/divisor;
        const auto distance = [&](int c) { return ((hi-c)*40+delta/2)/delta; };
        result.h = hi == r ? distance(b)-distance(g) :
            hi == g ? 80+distance(r)-distance(b) : 160+distance(g)-distance(r);
        if (result.h < 0) result.h += 240;
        if (result.h > 240) result.h -= 240;
    }
    return result;
}
inline int rgb(Hls colour) {
    if (!colour.s) {
        const int gray = colour.l*255/240;
        return (gray<<16)|(gray<<8)|gray;
    }
    const int upper = colour.l > 120 ? colour.l+colour.s-(colour.l*colour.s+120)/240 :
        (colour.l*(240+colour.s)+120)/240;
    const int lower = colour.l*2-upper;
    const auto channel = [&](int hue) {
        if (hue < 0) hue += 240;
        if (hue > 240) hue -= 240;
        const int value = hue < 40 ? lower+(hue*(upper-lower)+20)/40 :
            hue <= 120 ? upper : hue < 160 ? lower+((160-hue)*(upper-lower)+20)/40 : lower;
        return (value*255+120)/240;
    };
    return (channel(colour.h+80)<<16)|(channel(colour.h)<<8)|channel(colour.h-80);
}
inline int widget(const EditorSettings &settings,const std::string &name,bool background,int fallback) {
    for (const auto &style : settings.styles) if (style.lexer == "*" && style.name == name) {
        const int value = background ? style.background : style.foreground;
        if (value >= 0) return ((value&255)<<16)|(value&0xff00)|((value>>16)&255);
    }
    return fallback;
}
inline int resolve(int value,const EditorSettings &settings,bool saturated = false,bool hover = false) {
    if (value < 0 || !valid(value)) return -1;
    const bool dark = settings.theme == "Dark";
    if (isPalette(value)) {
        constexpr int light[]{0xf3f0cb,0xdbf3cb,0xcbdbf3,0xf3dbcb,0xf3cbee};
        constexpr int night[]{0x807848,0x568048,0x507094,0x804849,0x754880};
        const int index = value-paletteBase;
        value = widget(settings,std::string(dark ? "Tab color dark mode " : "Tab color ")+
            std::to_string(index+1),true,(dark ? night : light)[index]);
        // Notepad++ stores the colour in Windows' integer 0..240 HLS space.
        auto colour = hls(value);
        if (saturated) { colour.l = dark ? 146 : 140; colour.s = std::min(240,colour.s+(dark ? 100 : 30)); }
        if (hover) colour.l = std::min(240,colour.l+15);
        return rgb(colour);
    }
    if (!saturated && !hover) return value;
    auto colour = hls(value);
    if (saturated) { colour.l = dark ? 146 : 140; colour.s = std::min(240,colour.s+(dark ? 100 : 30)); }
    if (hover) colour.l = std::min(240,colour.l+15);
    return rgb(colour);
}
}

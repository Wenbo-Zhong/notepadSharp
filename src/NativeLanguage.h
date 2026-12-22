#pragma once
#include "Settings.h"
#include "InterfaceEnglish.h"

inline const std::string *nativeLanguageAttribute(const EditorSettings &settings,
    const std::string &path,const std::string &name) {
    const auto node = settings.dialogTranslations.find(path);
    if (node == settings.dialogTranslations.end()) return nullptr;
    const auto attribute = node->second.attributes.find(name);
    return attribute == node->second.attributes.end() ? nullptr : &attribute->second;
}
inline std::string nativeMiscString(const EditorSettings &settings,const std::string &key,const std::string &fallback) {
    const auto *text = nativeLanguageAttribute(settings,"MiscStrings/"+key,"value");
    if (text) return *text; // An explicitly empty MiscStrings value is valid in the original.
    return key.compare(0,13,"notepadsharp-") == 0 &&
        (settings.interfaceLanguage == "English" || settings.interfaceLanguage == "english") ? interfaceEnglish(fallback) : fallback;
}
inline std::string nativeCommandString(const EditorSettings &settings,int command,const std::string &fallback) {
    const auto found = settings.commandTranslations.find(command);
    std::string text = found == settings.commandTranslations.end() ? fallback : found->second;
    if (const auto tab = text.find('\t'); tab != std::string::npos) text.resize(tab);
    const auto cjk = text.find("(&");
    if (cjk != std::string::npos && cjk+3 < text.size() && text[cjk+3] == ')') text.erase(cjk,4);
    std::string label;
    for (size_t i = 0;i < text.size();++i) {
        if (text[i] != '&') label += text[i];
        else if (i+1 < text.size() && text[i+1] == '&') { label += '&'; ++i; }
    }
    if (label.size() > 3 && label.compare(label.size()-3,3,"...") == 0) label.resize(label.size()-3);
    return label;
}
inline bool nativeInterfaceRightToLeft(const EditorSettings &settings) {
    const auto *rtl = nativeLanguageAttribute(settings,"@NativeLanguage","RTL");
    return rtl && *rtl == "yes";
}
inline bool nativeEditorRightToLeft(const EditorSettings &settings) {
    const auto *rtl = nativeLanguageAttribute(settings,"@NativeLanguage","editZoneRTL");
    return nativeInterfaceRightToLeft(settings) && (!rtl || *rtl != "no");
}
inline void replaceNativeLanguageToken(std::string &text,const std::string &token,const std::string &value) {
    for (size_t position = 0;(position = text.find(token,position)) != std::string::npos;position += value.size())
        text.replace(position,token.size(),value);
}
struct NativeMessage {
    std::string title,body;
    bool rightToLeft = false;
};
inline NativeMessage nativeMessage(const EditorSettings &settings,const std::string &key,
    const std::string &defaultTitle,const std::string &defaultBody,int number = 0,const std::string *text = nullptr) {
    NativeMessage result{defaultTitle,defaultBody,nativeInterfaceRightToLeft(settings)};
    const auto *title = nativeLanguageAttribute(settings,"MessageBox/"+key,"title");
    const auto *body = nativeLanguageAttribute(settings,"MessageBox/"+key,"message");
    if (title && body && !title->empty() && !body->empty()) { result.title = *title; result.body = *body; }
    for (auto *value : {&result.title,&result.body}) {
        replaceNativeLanguageToken(*value,"$INT_REPLACE$",std::to_string(number));
        if (text) replaceNativeLanguageToken(*value,"$STR_REPLACE$",*text);
    }
    if (result.title.empty() || result.title == "0") result.title = nativeMiscString(settings,"common-error","错误");
    return result;
}

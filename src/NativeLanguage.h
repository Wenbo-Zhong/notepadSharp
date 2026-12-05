#pragma once
#include "Settings.h"

inline const std::string *nativeLanguageAttribute(const EditorSettings &settings,
    const std::string &path,const std::string &name) {
    const auto node = settings.dialogTranslations.find(path);
    if (node == settings.dialogTranslations.end()) return nullptr;
    const auto attribute = node->second.attributes.find(name);
    return attribute == node->second.attributes.end() ? nullptr : &attribute->second;
}
inline std::string nativeMiscString(const EditorSettings &settings,const std::string &key,const std::string &fallback) {
    const auto *text = nativeLanguageAttribute(settings,"MiscStrings/"+key,"value");
    return text ? *text : fallback; // An explicitly empty MiscStrings value is valid in the original.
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

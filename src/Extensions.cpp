#include "App.h"
#include "Scintilla.h"
#include "TextEncoding.h"
#include <algorithm>
#include <filesystem>

bool App::setCustomLanguages(const std::vector<CustomLanguage> &languages,
        const std::string &previousName,const std::string &newName) {
    if (!validateCustomLanguages(languages,settings_.resources)) return false;
    if ((!previousName.empty() || !newName.empty()) &&
        (previousName.empty() || newName.empty() || previousName == customLanguageTemplateKey ||
         !customLanguageFor(customLanguages_,{},previousName) ||
         (newName != customLanguageTemplateKey && !customLanguageFor(languages,{},newName)))) return false;
    if (customLanguageLoadFailed_) { host_.alert("语言目录尚未成功载入，请修复文件并重新载入后再保存。"); return false; }
    auto candidate = languages;
    if (stateLock_ != -1) {
        std::string error;
        if (!saveUdlDirectory(host_.stateDirectory(),candidate,customLanguageSources_,error,settings_.resources)) {
            host_.alert(error); return false;
        }
        if (!error.empty()) host_.alert(error);
    }
    // The original notifies every buffer using this UDL, including languages
    // detected from a filename. Resolve those references against the old library.
    if (!previousName.empty()) for (auto &doc : docs_) {
        const auto previous=syntaxForDocument(doc.id).custom;
        if (doc.customLanguage != customLanguageTemplateKey && previous && previous->name==previousName) {
            doc.language=-1; doc.customLanguage=newName;
        }
    }
    customLanguages_ = std::move(candidate); ++customLanguageRevision_;
    for (auto &doc : docs_) {
        if (!doc.customLanguage.empty() && doc.customLanguage != customLanguageTemplateKey &&
            !customLanguageFor(languages,doc.path,doc.customLanguage)) doc.customLanguage.clear();
        applyLexer(doc);
    }
    if (!previousName.empty()) host_.customLanguageReassigned(previousName,newName);
    touchTitles(); host_.settingsChanged(settings()); return true;
}
bool App::reloadCustomLanguages(std::string &error) {
    if (host_.stateDirectory().empty()) { error = "当前窗口没有配置目录。"; return false; }
    if (!loadUdlDirectory(host_.stateDirectory(),customLanguages_,customLanguageSources_,error,settings_.resources)) {
        customLanguageLoadFailed_ = true; return false;
    }
    customLanguageLoadFailed_ = false; ++customLanguageRevision_;
    for (auto &doc : docs_) {
        if (!doc.customLanguage.empty() && doc.customLanguage != customLanguageTemplateKey &&
            !customLanguageFor(customLanguages_,doc.path,doc.customLanguage)) doc.customLanguage.clear();
        applyLexer(doc);
    }
    touchTitles(); host_.settingsChanged(settings()); return true;
}
bool App::chooseCustomLanguage(const std::string &name) {
    auto *doc = active();
    if (!doc || doc->transient || (name != customLanguageTemplateKey &&
        !customLanguageFor(customLanguages_,documentIdentity(*doc),name))) return false;
    stopMacro(); apiDoc_ = 0; doc->language = -1; doc->customLanguage = name;
    doc->languageFromMenu = true;
    applyLexer(*doc); updateStatus(); return true;
}
bool App::setCustomLanguageTemplate(const CustomLanguage &language) {
    auto candidate = language;
    candidate.name = "new user define"; candidate.extensions.clear(); candidate.sourceFile.clear();
    if (!validateCustomLanguages({candidate},settings_.resources)) return false;
    customLanguageTemplate_ = std::move(candidate); ++customLanguageRevision_;
    for (auto &doc : docs_) if (doc.customLanguage == customLanguageTemplateKey) applyLexer(doc);
    touchTitles(); host_.settingsChanged(settings()); return true;
}
bool App::setScriptPlugins(const std::vector<ScriptPlugin> &plugins) {
    if (!validateScriptPlugins(plugins)) return false;
    if (stateLock_ != -1 && !saveScriptPlugins((std::filesystem::u8path(host_.stateDirectory())/"plugins.nse").u8string(),plugins)) return false;
    scriptPlugins_ = plugins; return true;
}
bool App::replaceSnapshot(int id,const std::string &expected,const std::string &text,std::string &error) {
    auto *doc = findDoc(id);
    if (!doc || doc->transient || sendTo(id,SCI_GETREADONLY)) { error = "文档已关闭或为只读。"; return false; }
    if (text.size() > 8*1024*1024 || expected.size() > 8*1024*1024 ||
        sendTo(id,SCI_GETLENGTH) != static_cast<intptr_t>(expected.size()) || documentText(id) != expected) {
        error = "文档已在预览后变化或超过 8 MiB；请重新取得快照。"; return false;
    }
    std::string checked;
    if (!TextEncoding::encode(text,"UTF-8",checked,error)) return false;
    if (text == expected) return true;
    size_t prefix = 0,suffix = 0;
    while (prefix < text.size() && prefix < expected.size() && text[prefix] == expected[prefix]) ++prefix;
    while (prefix && prefix < text.size() && (static_cast<unsigned char>(text[prefix])&0xC0) == 0x80) --prefix;
    while (suffix < text.size()-prefix && suffix < expected.size()-prefix &&
        text[text.size()-1-suffix] == expected[expected.size()-1-suffix]) ++suffix;
    while (suffix && (static_cast<unsigned char>(text[text.size()-suffix])&0xC0) == 0x80) --suffix;
    sendTo(id,SCI_BEGINUNDOACTION);
    sendTo(id,SCI_SETTARGETRANGE,prefix,static_cast<intptr_t>(expected.size()-suffix));
    sendTo(id,SCI_REPLACETARGET,text.size()-prefix-suffix,reinterpret_cast<intptr_t>(text.data()+prefix));
    sendTo(id,SCI_ENDUNDOACTION); touchTitles(); return true;
}
bool App::runPlugin(const std::string &source,std::string &output,std::string &error) {
    if (!active() || send(SCI_GETLENGTH) > 8*1024*1024 || send(SCI_GETSELECTIONS) != 1 || send(SCI_SELECTIONISRECTANGLE)) {
        error = "脚本需要不超过 8 MiB 的文档及单个普通选区。"; return false;
    }
    const auto id = active()->id;
    ScriptInput input{documentText(id),active()->path,static_cast<size_t>(send(SCI_GETSELECTIONSTART)),static_cast<size_t>(send(SCI_GETSELECTIONEND))};
    auto result = runScriptPlugin(source,input); output = std::move(result.output);
    if (!result.success) { error = std::move(result.error); return false; }
    if (result.text != input.text && !replaceSnapshot(id,input.text,result.text,error)) return false;
    sendTo(id,SCI_SETSEL,result.start,static_cast<intptr_t>(result.end)); return true;
}

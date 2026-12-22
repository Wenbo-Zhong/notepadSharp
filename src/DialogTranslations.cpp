#include "DialogTranslations.h"
#include <charconv>
#include <utility>
#include <set>

namespace {
bool resourceId(pugi::xml_node node,int &id) {
    const std::string text = node.attribute("id").value();
    const auto result = std::from_chars(text.data(),text.data()+text.size(),id);
    return !text.empty() && result.ec == std::errc() && result.ptr == text.data()+text.size();
}
bool readTranslationSection(pugi::xml_node node,const std::string &prefix,
    std::map<std::string,DialogTranslation> &result,size_t &count,size_t &used,uint64_t budget,
    std::string &error,const std::set<std::string> &skip = {}) {
    std::vector<std::pair<pugi::xml_node,std::string>> pending;
    if (node) pending.emplace_back(node,prefix);
    while (!pending.empty()) {
        auto [parent,path] = std::move(pending.back()); pending.pop_back();
        for (auto child : parent.children()) {
            if (child.type() != pugi::node_element) continue;
            const std::string name = child.name();
            if (parent == node && skip.count(name)) continue;
            if (name == "Item" || name == "ComboBox" || name == "Element") {
                if (path.empty()) {
                    error = "原版对话框语言层级无效："+path; return false;
                }
                continue;
            }
            const auto key = path.empty() ? name : path+"/"+name;
            auto [entry,inserted] = result.emplace(key,DialogTranslation{});
            // Message and miscellaneous lookups use firstChildElement in the
            // original. Some shipped files repeat keys; the first node wins.
            if (!inserted && parent == node && (prefix == "MessageBox" || prefix == "MiscStrings" || prefix == "Panels"))
                continue;
            if (!inserted) { error = "原版对话框语言节点重复："+key; return false; }
            auto &value = entry->second; used += key.size()+sizeof(value);
            for (auto attribute : child.attributes()) {
                if (!value.attributes.emplace(attribute.name(),attribute.value()).second) {
                    error = "原版对话框语言属性重复："+key; return false;
                }
                used += std::char_traits<char>::length(attribute.name())+std::char_traits<char>::length(attribute.value());
                ++count;
            }
            bool nested = false;
            for (auto control : child.children()) {
                if (control.type() != pugi::node_element) continue;
                const std::string tag = control.name();
                if (tag == "Item") {
                    int id = -1;
                    if (!resourceId(control,id)) {
                        error = "原版对话框语言控件编号或文字无效："+key; return false;
                    }
                    // Original language files contain -1 placeholders and absent name
                    // attributes. The native speaker ignores them; later nonempty
                    // repetitions replace the previous label of the same control.
                    if (id < 0 || !control.attribute("name")) continue;
                    const std::string text = control.attribute("name").value();
                    if (text.empty() && value.items.count(id)) continue;
                    if (const auto old = value.items.find(id);old != value.items.end()) used -= old->second.size();
                    else used += sizeof(id);
                    value.items[id] = text; used += text.size(); ++count;
                } else if (tag == "ComboBox") {
                    int id = -1;
                    if (!resourceId(control,id)) {
                        error = "原版对话框语言下拉控件编号无效："+key; return false;
                    }
                    if (id < 0) continue;
                    if (!value.combos.emplace(id,std::vector<std::string>{}).second) {
                        error = "原版对话框语言下拉控件编号无效："+key; return false;
                    }
                    auto &options = value.combos.at(id); used += sizeof(id)+sizeof(options);
                    for (auto option : control.children()) {
                        if (option.type() != pugi::node_element) continue;
                        if (std::string(option.name()) != "Element" || !option.attribute("name")) {
                            error = "原版对话框语言下拉选项无效："+key; return false;
                        }
                        options.emplace_back(option.attribute("name").value());
                        used += sizeof(std::string)+options.back().size(); ++count;
                    }
                } else if (tag != "Element") nested = true;
            }
            if (nested) {
                // Queue only the container's non-control children through this node.
                // The loop above already consumed its direct resource controls.
                pending.emplace_back(child,key);
            }
            if (used > budget) { error = "原版对话框语言超过会话元数据资源预算。"; return false; }
        }
    }
    return true;
}
}
bool importDialogTranslations(pugi::xml_node node,EditorSettings &settings,
    size_t &translated,std::string &error) {
    std::map<std::string,DialogTranslation> result;
    size_t count = 0,used = 0;
    if (!readTranslationSection(node,{},result,count,used,
        ResourceLimits::mib(settings.resources.sessionMetadataMiB),error)) return false;
    settings.dialogTranslations = std::move(result); translated += count; return true;
}
bool importNativeLanguageTranslations(pugi::xml_node language,EditorSettings &settings,
    size_t &translated,std::string &error) {
    std::map<std::string,DialogTranslation> result;
    size_t count = 0,used = 0;
    const auto budget = ResourceLimits::mib(settings.resources.sessionMetadataMiB);
    if (!readTranslationSection(language.child("Dialog"),{},result,count,used,budget,error) ||
        !readTranslationSection(language.child("MessageBox"),"MessageBox",result,count,used,budget,error) ||
        !readTranslationSection(language.child("MiscStrings"),"MiscStrings",result,count,used,budget,error) ||
        !readTranslationSection(language,"Panels",result,count,used,budget,error,
            {"Menu","Dialog","MessageBox","MiscStrings","NotepadSharp"})) return false;
    for (auto text : language.child("NotepadSharp").children("Text")) {
        const std::string source = text.attribute("source").value();
        if (source.empty() || !text.attribute("value") ||
            !result.emplace("NotepadSharp/Text/"+source,DialogTranslation{}).second) {
            error = "NotepadSharp 自有文字翻译无效或重复。"; return false;
        }
        result.at("NotepadSharp/Text/"+source).attributes["value"] = text.attribute("value").value();
        used += source.size()+std::char_traits<char>::length(text.attribute("value").value())+sizeof(DialogTranslation);
        ++count;
        if (used > budget) { error = "NotepadSharp 自有文字翻译超过资源预算。"; return false; }
    }
    auto &metadata = result["@NativeLanguage"];
    used += sizeof(metadata)+std::char_traits<char>::length("@NativeLanguage");
    for (const auto *name : {"RTL","editZoneRTL"}) if (auto attribute = language.attribute(name)) {
        metadata.attributes[name] = attribute.value();
        used += std::char_traits<char>::length(name)+std::char_traits<char>::length(attribute.value()); ++count;
    }
    if (used > budget) { error = "原版界面语言超过会话元数据资源预算。"; return false; }
    settings.dialogTranslations = std::move(result); translated += count; return true;
}
const DialogTranslation *dialogTranslation(const EditorSettings &settings,const std::string &path) {
    const auto found = settings.dialogTranslations.find(path);
    return found == settings.dialogTranslations.end() ? nullptr : &found->second;
}
std::string dialogAttribute(const EditorSettings &settings,const std::string &path,
    const std::string &attribute,const std::string &fallback) {
    const auto *translation = dialogTranslation(settings,path);
    if (!translation) return fallback;
    const auto found = translation->attributes.find(attribute);
    return found == translation->attributes.end() || found->second.empty() ? fallback : found->second;
}
std::string dialogItem(const EditorSettings &settings,const std::string &path,int id,const std::string &fallback) {
    const auto *translation = dialogTranslation(settings,path);
    if (!translation) return fallback;
    const auto found = translation->items.find(id);
    return found == translation->items.end() || found->second.empty() ? fallback : found->second;
}

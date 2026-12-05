#include "DocumentTools.h"
#include "DocumentJavascript.h"
#include "TextEncoding.h"
#include "cmark-gfm.h"
#include "cmark-gfm-extension_api.h"
#include "cmark-gfm-core-extensions.h"
#include "chunk.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <vector>

namespace {
cmark_node *mathMatch(cmark_syntax_extension *,cmark_parser *,cmark_node *,unsigned char character,
                      cmark_inline_parser *parser) {
    if (character != '$') return nullptr;
    const auto *chunk = cmark_inline_parser_get_chunk(parser);
    const int begin = cmark_inline_parser_get_offset(parser);
    const bool display = cmark_inline_parser_peek_at(parser,begin+1) == '$';
    const int width = display ? 2 : 1, content = begin+width;
    if (content >= chunk->len || (!display && (chunk->data[content] == ' ' || chunk->data[content] == '\n')))
        return nullptr;
    int end = content;
    for (; end < chunk->len && end-content <= 16384; ++end) {
        if (chunk->data[end] == '\\') { ++end; continue; }
        if (!display && chunk->data[end] == '\n') return nullptr;
        if (chunk->data[end] != '$' || (display && (end+1 >= chunk->len || chunk->data[end+1] != '$'))) continue;
        if (end == content || (!display && (chunk->data[end-1] == ' ' ||
            (end+1 < chunk->len && chunk->data[end+1] >= '0' && chunk->data[end+1] <= '9')))) continue;
        try {
            std::string text(reinterpret_cast<const char *>(chunk->data+content),static_cast<size_t>(end-content));
            auto *node = cmark_node_new(CMARK_NODE_CUSTOM_INLINE);
            cmark_node_set_on_enter(node,text.c_str());
            cmark_node_set_on_exit(node,display ? "display" : "inline");
            cmark_inline_parser_set_offset(parser,end+width);
            return node;
        } catch (...) { return nullptr; }
    }
    return nullptr;
}
void replace(cmark_node *node,const std::string &markup) {
    auto *replacement = cmark_node_new(CMARK_NODE_CUSTOM_INLINE);
    cmark_node_set_on_enter(replacement,markup.c_str());
    cmark_node_insert_before(node,replacement); cmark_node_unlink(node); cmark_node_free(node);
}
void replaceAll(std::string &text,const std::string &from,const std::string &to) {
    size_t pos = 0;
    while ((pos = text.find(from,pos)) != std::string::npos) { text.replace(pos,from.size(),to); pos += to.size(); }
}
}
std::string DocumentTools::escapeHtml(const std::string &text) {
    std::string result;
    for (char c : text) {
        switch (c) {
        case '&': result += "&amp;"; break;
        case '<': result += "&lt;"; break;
        case '>': result += "&gt;"; break;
        case '"': result += "&quot;"; break;
        case '\'': result += "&#39;"; break;
        default: result += c;
        }
    }
    return result;
}
bool DocumentTools::markdown(const std::string &input,std::string &html,std::string &error,const MarkdownOptions &options) {
    error.clear();
    std::string checked;
    const auto &limits = options.resources;
    const auto outputLimit = ResourceLimits::mib(limits.markdownOutputMiB);
    if (!validateResourceLimits(limits) || input.size() > ResourceLimits::mib(limits.markdownInputMiB) ||
        !TextEncoding::encode(input,"UTF-8",checked,error)) {
        if (error.empty()) error = "Markdown 输入超过资源限额。"; return false;
    }
    try {
        static std::once_flag registered;
        std::call_once(registered,[] { cmark_gfm_core_extensions_ensure_registered(); });
        auto freeExtension = [](cmark_syntax_extension *extension) {
            cmark_syntax_extension_free(cmark_get_default_mem_allocator(),extension);
        };
        using Extension = std::unique_ptr<cmark_syntax_extension,decltype(freeExtension)>;
        // This extension is local to the parser, so documents can render concurrently.
        Extension maths(cmark_syntax_extension_new("notepadsharp_math"),freeExtension);
        auto *chars = cmark_llist_append(cmark_get_default_mem_allocator(),nullptr,reinterpret_cast<void *>('$'));
        cmark_syntax_extension_set_special_inline_chars(maths.get(),chars);
        cmark_syntax_extension_set_match_inline_func(maths.get(),mathMatch);
        using Parser = std::unique_ptr<cmark_parser,decltype(&cmark_parser_free)>;
        Parser parser(cmark_parser_new(CMARK_OPT_VALIDATE_UTF8|CMARK_OPT_FOOTNOTES),cmark_parser_free);
        for (const char *name : {"table","strikethrough","autolink","tagfilter","tasklist"})
            cmark_parser_attach_syntax_extension(parser.get(),cmark_find_syntax_extension(name));
        cmark_parser_attach_syntax_extension(parser.get(),maths.get());
        cmark_parser_feed(parser.get(),input.data(),input.size());
        using Node = std::unique_ptr<cmark_node,decltype(&cmark_node_free)>;
        Node document(cmark_parser_finish(parser.get()),cmark_node_free);
        if (!document) throw std::runtime_error("Markdown 解析失败。");
        std::unique_ptr<cmark_iter,decltype(&cmark_iter_free)> iterator(cmark_iter_new(document.get()),cmark_iter_free);
        std::vector<cmark_node *> nodes;
        while (cmark_iter_next(iterator.get()) != CMARK_EVENT_DONE)
            if (cmark_iter_get_event_type(iterator.get()) == CMARK_EVENT_ENTER) {
                auto *node = cmark_iter_get_node(iterator.get());
                if (cmark_node_get_type(node) == CMARK_NODE_CUSTOM_INLINE ||
                    (options.image && cmark_node_get_type(node) == CMARK_NODE_IMAGE)) nodes.push_back(node);
            }
        std::reverse(nodes.begin(),nodes.end());
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(10);
        size_t renderedBytes = 0, count = 0;
        for (auto *node : nodes) {
            if (++count > 2048 || std::chrono::steady_clock::now() > deadline)
                throw std::runtime_error("Markdown 图片/公式数量或渲染时间超过限制。");
            std::string markup;
            if (cmark_node_get_type(node) == CMARK_NODE_IMAGE) {
                std::string alternate;
                auto *children = cmark_iter_new(node);
                while (cmark_iter_next(children) != CMARK_EVENT_DONE)
                    if (cmark_iter_get_event_type(children) == CMARK_EVENT_ENTER)
                        if (const auto *literal = cmark_node_get_literal(cmark_iter_get_node(children))) alternate += literal;
                cmark_iter_free(children);
                markup = options.image(cmark_node_get_url(node),alternate);
            } else {
                const std::string tex = cmark_node_get_on_enter(node);
                const bool display = std::string(cmark_node_get_on_exit(node)) == "display";
                if (options.math) markup = options.math(tex,display);
                else {
                    std::string svg,why;
                    if (!DocumentJavascript::math(tex,display,svg,why,limits)) throw std::runtime_error(why);
                    markup = display ? "<br>"+svg+"<br>" : svg;
                }
            }
            if (markup.size() > outputLimit-renderedBytes) throw std::runtime_error("Markdown 预览结果超过资源限额。");
            renderedBytes += markup.size();
            replace(node,markup);
        }
        std::unique_ptr<char,decltype(&std::free)> rendered(
            cmark_render_html(document.get(),CMARK_OPT_DEFAULT,cmark_parser_get_syntax_extensions(parser.get())),std::free);
        if (!rendered || std::char_traits<char>::length(rendered.get()) > outputLimit)
            throw std::runtime_error("Markdown 预览结果超过资源限额。");
        std::string result(rendered.get());
        replaceAll(result,"<table>","<table border=\"1\" cellspacing=\"0\" cellpadding=\"6\">");
        replaceAll(result,"<input type=\"checkbox\" checked=\"\" disabled=\"\" />","☑ ");
        replaceAll(result,"<input type=\"checkbox\" disabled=\"\" />","☐ ");
        result = "<html><head><meta charset=\"utf-8\"></head><body bgcolor=\"#ffffff\" text=\"#202020\">"+result+"</body></html>";
        if (result.size() > outputLimit) throw std::runtime_error("Markdown 预览结果超过资源限额。");
        html = std::move(result);
        return true;
    } catch (const std::exception &failure) { error = failure.what(); return false; }
}

#include "DocumentTools.h"
#include "TextEncoding.h"
#include "DocumentJavascript.h"
#include "pugixml.hpp"
#include "picosha2.h"
#include "Sha512.h"
#include "md5.h"
#include "sha1.h"
#include "sha3.h"
#include "crc32.h"
#include <algorithm>
#include <cstdlib>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <set>

namespace {
class LimitedBuffer final : public std::streambuf {
    size_t limit_;
public:
    explicit LimitedBuffer(size_t limit) : limit_(limit) {}
    std::string value;
    std::streamsize xsputn(const char *text,std::streamsize size) override {
        if (size < 0 || static_cast<size_t>(size) > limit_-value.size()) throw std::runtime_error("格式化结果超过资源限额。");
        value.append(text,static_cast<size_t>(size)); return size;
    }
    int_type overflow(int_type c) override {
        if (traits_type::eq_int_type(c,traits_type::eof())) return traits_type::not_eof(c);
        const char value = traits_type::to_char_type(c); xsputn(&value,1); return c;
    }
};
bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
bool utf8(const std::string &text, std::string &error) {
    std::string bytes;
    return TextEncoding::encode(text,"UTF-8",bytes,error);
}
// Recursive descent validates the complete grammar and retains every original
// string/number lexeme. Large numbers, duplicate keys and order are unchanged.
class JsonFormatter {
    const std::string &source_;
    size_t pos_ = 0;
    int indent_;
    size_t limit_;
    std::string result_;
    [[noreturn]] void fail() const {
        throw std::runtime_error("JSON 语法错误，UTF-8 字节位置 " + std::to_string(pos_ + 1) + "。");
    }
    void skip() { while (pos_ < source_.size() && space(source_[pos_])) ++pos_; }
    bool take(char c) {
        skip();
        if (pos_ < source_.size() && source_[pos_] == c) { ++pos_; return true; }
        return false;
    }
    void emit(const std::string &value) {
        if (value.size() > limit_ - result_.size()) throw std::runtime_error("格式化结果超过资源限额。");
        result_ += value;
    }
    void newline(int depth) { emit("\n" + std::string(static_cast<size_t>(depth * indent_),' ')); }
    unsigned escapeCode() {
        unsigned code = 0;
        for (int i = 0; i < 4; ++i) {
            if (pos_ >= source_.size() || hex(source_[pos_]) < 0) fail();
            code = code * 16 + hex(source_[pos_++]);
        }
        return code;
    }
    void string() {
        skip();
        const auto begin = pos_;
        if (pos_ >= source_.size() || source_[pos_++] != '"') fail();
        while (pos_ < source_.size()) {
            const unsigned char c = source_[pos_++];
            if (c == '"') { emit(source_.substr(begin,pos_-begin)); return; }
            if (c < 0x20) fail();
            if (c != '\\') continue;
            if (pos_ >= source_.size()) fail();
            const char escaped = source_[pos_++];
            if (escaped == 'u') {
                const auto code = escapeCode();
                if (code >= 0xD800 && code <= 0xDBFF) {
                    if (pos_ + 2 > source_.size() || source_.substr(pos_,2) != "\\u") fail();
                    pos_ += 2;
                    const auto low = escapeCode();
                    if (low < 0xDC00 || low > 0xDFFF) fail();
                } else if (code >= 0xDC00 && code <= 0xDFFF) fail();
            } else if (std::string("\"\\/bfnrt").find(escaped) == std::string::npos) fail();
        }
        fail();
    }
    bool digit() const { return pos_ < source_.size() && source_[pos_] >= '0' && source_[pos_] <= '9'; }
    void number() {
        const auto begin = pos_;
        if (pos_ < source_.size() && source_[pos_] == '-') ++pos_;
        if (!digit()) fail();
        if (source_[pos_] == '0') ++pos_;
        else while (digit()) ++pos_;
        if (pos_ < source_.size() && source_[pos_] == '.') {
            ++pos_; if (!digit()) fail();
            while (digit()) ++pos_;
        }
        if (pos_ < source_.size() && (source_[pos_] == 'e' || source_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < source_.size() && (source_[pos_] == '+' || source_[pos_] == '-')) ++pos_;
            if (!digit()) fail();
            while (digit()) ++pos_;
        }
        emit(source_.substr(begin,pos_-begin));
    }
    void value(int depth) {
        if (depth > 256) throw std::runtime_error("JSON 嵌套超过 256 层。");
        skip();
        if (pos_ >= source_.size()) fail();
        const char c = source_[pos_];
        if (c == '"') { string(); return; }
        if (c == '{' || c == '[') {
            ++pos_; emit(std::string(1,c));
            const char close = c == '{' ? '}' : ']';
            if (take(close)) { emit(std::string(1,close)); return; }
            do {
                newline(depth+1);
                if (c == '{') {
                    string(); if (!take(':')) fail(); emit(": ");
                }
                value(depth+1);
                if (!take(',')) break;
                emit(",");
            } while (true);
            if (!take(close)) fail();
            newline(depth); emit(std::string(1,close)); return;
        }
        for (const char *literal : {"true","false","null"}) {
            const std::string word(literal);
            if (source_.compare(pos_,word.size(),word) == 0) { pos_ += word.size(); emit(word); return; }
        }
        number();
    }
public:
    JsonFormatter(const std::string &source, int indent,size_t limit) : source_(source), indent_(indent),limit_(limit) {}
    std::string run() { value(0); skip(); if (pos_ != source_.size()) fail(); return result_; }
};

bool whitespace(const char *value) {
    for (; *value; ++value) if (!space(*value)) return false;
    return true;
}
bool xmlCharacter(unsigned c) {
    return c == 9 || c == 10 || c == 13 || (c >= 0x20 && c <= 0xD7FF) ||
           (c >= 0xE000 && c <= 0xFFFD) || (c >= 0x10000 && c <= 0x10FFFF);
}
unsigned scalar(const std::string &text,size_t &i) {
    const unsigned char first = text[i++];
    if (first < 128) return first;
    int count = first < 0xE0 ? 1 : first < 0xF0 ? 2 : 3;
    unsigned value = first & ((1u<<(6-count))-1);
    while (count--) value = value*64+(static_cast<unsigned char>(text[i++])&63);
    return value;
}
bool xmlName(const std::string &name) {
    if (name.empty()) return false;
    bool first = true;
    for (size_t i = 0; i < name.size();) {
        const unsigned c = scalar(name,i);
        const bool start = c == ':' || c == '_' || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= 0xC0 && c <= 0xD6) || (c >= 0xD8 && c <= 0xF6) || (c >= 0xF8 && c <= 0x2FF) ||
            (c >= 0x370 && c <= 0x37D) || (c >= 0x37F && c <= 0x1FFF) || c == 0x200C || c == 0x200D ||
            (c >= 0x2070 && c <= 0x218F) || (c >= 0x2C00 && c <= 0x2FEF) || (c >= 0x3001 && c <= 0xD7FF) ||
            (c >= 0xF900 && c <= 0xFDCF) || (c >= 0xFDF0 && c <= 0xFFFD) || (c >= 0x10000 && c <= 0xEFFFF);
        if (!start && (first || !(c == '-' || c == '.' || (c >= '0' && c <= '9') || c == 0xB7 ||
                                 (c >= 0x300 && c <= 0x36F) || (c >= 0x203F && c <= 0x2040)))) return false;
        first = false;
    }
    return true;
}
void xmlNode(const pugi::xml_node &node, std::ostream &out, int depth, int indent, bool preserve) {
    if (depth > 256) throw std::runtime_error("XML 嵌套超过 256 层。");
    const std::string padding(static_cast<size_t>(depth*indent),' ');
    if (node.type() != pugi::node_element) {
        out << padding; node.print(out,"",pugi::format_raw,pugi::encoding_utf8); out << '\n'; return;
    }
    const auto attribute = node.attribute("xml:space");
    if (attribute) preserve = std::string(attribute.value()) == "preserve" ||
                              (preserve && std::string(attribute.value()) != "default");
    bool hasElement = false, mixed = preserve;
    for (auto child : node.children()) {
        hasElement |= child.type() == pugi::node_element;
        mixed |= child.type() == pugi::node_cdata ||
                 (child.type() == pugi::node_pcdata && !whitespace(child.value()));
    }
    // All text-only and mixed-content subtrees keep their exact character data.
    if (mixed || !hasElement) {
        out << padding; node.print(out,"",pugi::format_raw,pugi::encoding_utf8); out << '\n'; return;
    }
    pugi::xml_document shallow;
    auto opening = shallow.append_copy(node);
    opening.remove_children();
    std::ostringstream tag; opening.print(tag,"",pugi::format_raw,pugi::encoding_utf8);
    auto value = tag.str();
    const auto slash = value.rfind("/>");
    if (slash == std::string::npos) throw std::runtime_error("XML 排版失败。");
    out << padding << value.substr(0,slash) << ">\n";
    for (auto child : node.children()) {
        if (child.type() == pugi::node_pcdata && whitespace(child.value())) continue;
        xmlNode(child,out,depth+1,indent,preserve);
    }
    out << padding << "</" << node.name() << ">\n";
}
void validateXmlTree(const pugi::xml_node &node,int depth) {
    if (depth > 256) throw std::runtime_error("XML 嵌套超过 256 层。");
    if (node.type() == pugi::node_element && !xmlName(node.name())) throw std::runtime_error("XML 元素名称无效。");
    std::set<std::string> attributes;
    for (auto attribute : node.attributes())
        if (!xmlName(attribute.name()) || !attributes.insert(attribute.name()).second)
            throw std::runtime_error("XML 属性名称无效或重复。");
    if (node.type() == pugi::node_comment && std::string(node.value()).find("--") != std::string::npos)
        throw std::runtime_error("XML 注释不能包含 --。");
    for (auto child : node.children()) validateXmlTree(child,depth+1);
}
// pugixml deliberately does not resolve DTD entities. Reject unsupported
// entities instead of silently changing them to literal text while formatting.
void checkXmlEntities(const std::string &input) {
    size_t pos = 0;
    while (pos < input.size()) {
        if (input.compare(pos,4,"<!--") == 0 || input.compare(pos,9,"<![CDATA[") == 0 ||
            input.compare(pos,2,"<?") == 0) {
            const auto marker = input.compare(pos,4,"<!--") == 0 ? "-->" :
                                input.compare(pos,9,"<![CDATA[") == 0 ? "]]>" : "?>";
            const auto end = input.find(marker,pos+2);
            if (end == std::string::npos) return; // Parser supplies the precise error.
            pos = end + std::char_traits<char>::length(marker); continue;
        }
        if (input.compare(pos,9,"<!DOCTYPE") == 0)
            throw std::runtime_error("XML 格式化不支持 DTD；请先移除或展开实体定义。");
        if (input[pos++] != '&') continue;
        const auto end = input.find(';',pos);
        if (end == std::string::npos || end-pos > 32) throw std::runtime_error("XML 实体引用无效。");
        const auto entity = input.substr(pos,end-pos);
        if (entity != "lt" && entity != "gt" && entity != "amp" && entity != "quot" && entity != "apos") {
            if (entity.size() < 2 || entity[0] != '#') throw std::runtime_error("XML 包含未定义实体。");
            const bool hexadecimal = entity[1] == 'x';
            unsigned code = 0; const size_t first = hexadecimal ? 2 : 1;
            if (first == entity.size()) throw std::runtime_error("XML 字符引用无效。");
            for (size_t i = first; i < entity.size(); ++i) {
                const auto n = hexadecimal ? hex(entity[i]) : entity[i] >= '0' && entity[i] <= '9' ? entity[i]-'0' : -1;
                if (n < 0 || code > 0x10FFFF/ (hexadecimal ? 16u : 10u)) throw std::runtime_error("XML 字符引用无效。");
                code = code*(hexadecimal ? 16 : 10)+n;
            }
            if (!(code == 9 || code == 10 || code == 13 || (code >= 0x20 && code <= 0xD7FF) ||
                  (code >= 0xE000 && code <= 0xFFFD) || (code >= 0x10000 && code <= 0x10FFFF)))
                throw std::runtime_error("XML 字符引用不属于有效 XML 字符。");
        }
        pos = end+1;
    }
}
void checkXmlMarkup(const std::string &input) {
    const size_t beginning = input.compare(0,3,"\xEF\xBB\xBF") == 0 ? 3 : 0;
    size_t pos = beginning;
    while (pos < input.size()) {
        if (input[pos] != '<') {
            const auto end = input.find('<',pos);
            const auto close = input.find("]]>",pos);
            if (close != std::string::npos && (end == std::string::npos || close < end))
                throw std::runtime_error("XML 文本不能包含字面 ]]>。");
            pos = end == std::string::npos ? input.size() : end; continue;
        }
        bool special = false;
        for (const auto &pair : {std::pair<const char *,const char *>{"<!--","-->"},
                                {"<![CDATA[","]]>"},{"<?","?>"}}) {
            if (input.compare(pos,std::char_traits<char>::length(pair.first),pair.first) != 0) continue;
            if (input.compare(pos,2,"<?") == 0) {
                size_t endName = pos+2;
                while (endName < input.size() && !space(input[endName]) && input[endName] != '?') ++endName;
                auto name = input.substr(pos+2,endName-pos-2);
                for (auto &c : name) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c-'A'+'a');
                if (name == "xml" && (pos != beginning || input.substr(pos+2,3) != "xml"))
                    throw std::runtime_error("XML 声明必须位于文档开头。");
            }
            const auto end = input.find(pair.second,pos+2);
            if (end == std::string::npos) throw std::runtime_error("XML 标记未闭合。");
            pos = end+std::char_traits<char>::length(pair.second);
            special = true; break;
        }
        if (special) continue;
        {
            char quote = 0; bool closed = false;
            for (++pos; pos < input.size(); ++pos) {
                const char c = input[pos];
                if (c == '<') throw std::runtime_error("XML 标签及属性不能包含字面 <。");
                if (quote) { if (c == quote) quote = 0; }
                else if (c == '"' || c == '\'') quote = c;
                else if (c == '>') { ++pos; closed = true; break; }
            }
            if (!closed) throw std::runtime_error("XML 标签未闭合。");
        }
    }
}
const std::string alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
std::string base64Encode(const std::string &input) {
    std::string result; result.reserve((input.size()+2)/3*4);
    for (size_t i = 0; i < input.size(); i += 3) {
        const auto count = std::min<size_t>(3,input.size()-i);
        unsigned bits = static_cast<unsigned char>(input[i]) << 16;
        if (count > 1) bits |= static_cast<unsigned char>(input[i+1]) << 8;
        if (count > 2) bits |= static_cast<unsigned char>(input[i+2]);
        result += alphabet[(bits>>18)&63]; result += alphabet[(bits>>12)&63];
        result += count > 1 ? alphabet[(bits>>6)&63] : '=';
        result += count > 2 ? alphabet[bits&63] : '=';
    }
    return result;
}
std::string base64Decode(const std::string &input,size_t limit) {
    size_t count = 0; char previous = 0,last = 0;
    for (char c : input) if (!space(c)) { ++count; previous = last; last = c; }
    if (count%4) throw std::runtime_error("Base64 长度必须为 4 的倍数。");
    const auto size = count/4*3-(count && last == '=' ? (previous == '=' ? 2 : 1) : 0);
    if (size > limit) throw std::runtime_error("文本转换结果超过资源限额。");
    std::string compact, result;
    compact.reserve(count); result.reserve(size);
    for (char c : input) if (!space(c)) compact += c;
    if (compact.size()%4) throw std::runtime_error("Base64 长度必须为 4 的倍数。");
    for (size_t i = 0; i < compact.size(); i += 4) {
        unsigned bits = 0; int padding = 0;
        for (int j = 0; j < 4; ++j) {
            const char c = compact[i+j];
            if (c == '=') {
                if (j < 2 || i+4 != compact.size()) throw std::runtime_error("Base64 填充位置无效。");
                ++padding; bits <<= 6;
            } else {
                const auto n = alphabet.find(c);
                if (padding || n == std::string::npos) throw std::runtime_error("Base64 字符无效。");
                bits = (bits<<6) | static_cast<unsigned>(n);
            }
        }
        if ((padding == 2 && (bits & 0xFFFF)) || (padding == 1 && (bits & 0xFF)))
            throw std::runtime_error("Base64 填充位必须为零。");
        result += static_cast<char>(bits>>16);
        if (padding < 2) result += static_cast<char>(bits>>8);
        if (!padding) result += static_cast<char>(bits);
    }
    return result;
}
}

bool DocumentTools::transform(Operation operation,const std::string &input,int indent,
                              std::string &output,std::string &error,const ResourceLimits &limits) {
    error.clear();
    const auto inputLimit = ResourceLimits::mib(limits.toolInputMiB),outputLimit = ResourceLimits::mib(limits.toolOutputMiB);
    if (!validateResourceLimits(limits) || input.size() > inputLimit || indent < 1 || indent > 16) {
        error = "文本转换输入超过资源限额或缩进不在 1–16 内。"; return false;
    }
    try {
        std::string result;
        switch (operation) {
        case Operation::Javascript:
            if (!utf8(input,error) || !DocumentJavascript::format(input,indent,result,error,limits)) return false;
            break;
        case Operation::Md5: result = MD5()(input.data(),input.size()); break;
        case Operation::Sha1: result = SHA1()(input.data(),input.size()); break;
        case Operation::Sha512: { Sha512 hash; hash.add(input.data(),input.size()); result = hash.hex(); break; }
        case Operation::Sha3: result = SHA3(SHA3::Bits256)(input.data(),input.size()); break;
        case Operation::Crc32: result = CRC32()(input.data(),input.size()); break;
        case Operation::Json:
            if (!utf8(input,error)) return false;
            result = JsonFormatter(input,indent,static_cast<size_t>(outputLimit)).run(); break;
        case Operation::Xml: {
            if (!utf8(input,error) || input.find('\0') != std::string::npos) { error = "XML 包含无效字符。"; return false; }
            checkXmlEntities(input);
            checkXmlMarkup(input);
            for (size_t i = 0; i < input.size();) if (!xmlCharacter(scalar(input,i))) throw std::runtime_error("XML 包含无效字符。");
            pugi::xml_document document;
            const auto parsed = document.load_buffer(input.data(),input.size(),pugi::parse_full | pugi::parse_ws_pcdata,pugi::encoding_utf8);
            if (!parsed) { error = "XML 语法错误，字节位置 " + std::to_string(parsed.offset+1) + "：" + parsed.description(); return false; }
            size_t roots = 0;
            for (auto node : document.children()) {
                if (node.type() == pugi::node_element) ++roots;
                if (node.type() == pugi::node_pcdata && !whitespace(node.value())) throw std::runtime_error("XML 根元素外存在文本。");
                if (node.type() == pugi::node_cdata) throw std::runtime_error("CDATA 必须位于 XML 根元素内部。");
            }
            if (roots != 1) throw std::runtime_error("XML 必须包含一个根元素。");
            validateXmlTree(document,-1);
            LimitedBuffer buffer(static_cast<size_t>(outputLimit)); std::ostream stream(&buffer); stream.exceptions(std::ios::badbit|std::ios::failbit);
            for (auto node : document.children()) if (node.type() != pugi::node_pcdata) xmlNode(node,stream,0,indent,false);
            result = std::move(buffer.value); if (!result.empty()) result.pop_back(); break;
        }
        case Operation::Base64Encode:
            if ((input.size()+2)/3*4 > outputLimit) throw std::runtime_error("文本转换结果超过资源限额。");
            result = base64Encode(input); break;
        case Operation::Base64Decode:
            result = base64Decode(input,static_cast<size_t>(outputLimit));
            if (!utf8(result,error)) { error = "解码结果不是 UTF-8 文本；请使用二进制编辑功能处理。"; return false; }
            break;
        case Operation::UrlEncode:
            for (unsigned char c : input) {
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                    c == '-' || c == '.' || c == '_' || c == '~') result += static_cast<char>(c);
                else { result += '%'; result += "0123456789ABCDEF"[c>>4]; result += "0123456789ABCDEF"[c&15]; }
                if (result.size() > outputLimit) throw std::runtime_error("文本转换结果超过资源限额。");
            }
            break;
        case Operation::UrlDecode:
            for (size_t i = 0; i < input.size(); ++i) {
                if (result.size() == outputLimit) throw std::runtime_error("文本转换结果超过资源限额。");
                if (input[i] != '%') { result += input[i]; continue; }
                if (i+2 >= input.size() || hex(input[i+1]) < 0 || hex(input[i+2]) < 0) throw std::runtime_error("URL 百分号转义无效。");
                result += static_cast<char>(hex(input[i+1])*16+hex(input[i+2])); i += 2;
            }
            if (!utf8(result,error)) { error = "URL 解码结果不是 UTF-8 文本。"; return false; }
            break;
        case Operation::Sha256: result = picosha2::hash256_hex_string(input); break;
        }
        if (result.size() > outputLimit) { error = "文本转换结果超过资源限额。"; return false; }
        output = std::move(result); return true;
    } catch (const std::exception &exception) { error = exception.what(); return false; }
}

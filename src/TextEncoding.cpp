#include "TextEncoding.h"
#include "IcuData.h"
#include <unicode/ucnv.h>
#include <unicode/ucnv_err.h>
#include <unicode/ucsdet.h>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>
namespace {
struct Converter {
    UConverter *value = nullptr;
    explicit Converter(const std::string &name) {
        initializeIcuData();
        UErrorCode status = U_ZERO_ERROR;
        value = ucnv_open(name.c_str(), &status);
        if (U_FAILURE(status)) throw std::runtime_error(u_errorName(status));
        ucnv_setToUCallBack(value, UCNV_TO_U_CALLBACK_STOP, nullptr, nullptr, nullptr, &status);
        ucnv_setFromUCallBack(value, UCNV_FROM_U_CALLBACK_STOP, nullptr, nullptr, nullptr, &status);
        ucnv_setFallback(value, false);
    }
    ~Converter() { if(value) ucnv_close(value); }
};
std::string converterName(const std::string &name) {
    if(name=="UTF-8 BOM") return "UTF-8";
    if(name=="UTF-16 LE") return "UTF-16LE";
    if(name=="UTF-16 BE") return "UTF-16BE";
    if(name=="UTF-32 LE") return "UTF-32LE";
    if(name=="UTF-32 BE") return "UTF-32BE";
    if(name=="UTF-16 LE (no BOM)") return "UTF-16LE";
    if(name=="UTF-16 BE (no BOM)") return "UTF-16BE";
    if(name=="UTF-32 LE (no BOM)") return "UTF-32LE";
    if(name=="UTF-32 BE (no BOM)") return "UTF-32BE";
    if(name=="Latin-1") return "ISO-8859-1";
    return name;
}
std::string bomFor(const std::string &name) {
    if(name=="UTF-8 BOM"||name=="UTF-8") return std::string("\xef\xbb\xbf",3);
    if(name=="UTF-16 LE") return std::string("\xff\xfe",2);
    if(name=="UTF-16 BE") return std::string("\xfe\xff",2);
    if(name=="UTF-32 LE") return std::string("\xff\xfe\0\0",4);
    if(name=="UTF-32 BE") return std::string("\0\0\xfe\xff",4);
    return {};
}
void checkSize(size_t size) {
    if(size>static_cast<size_t>(std::numeric_limits<int32_t>::max()))
        throw std::runtime_error("Text exceeds encoding converter size limit");
}
std::string convert(const std::string &bytes,const std::string &from,const std::string &to) {
    checkSize(bytes.size());
    Converter input(from), output(to);
    UErrorCode status=U_ZERO_ERROR;
    auto count=ucnv_toUChars(input.value,nullptr,0,bytes.data(),static_cast<int32_t>(bytes.size()),&status);
    if(status!=U_BUFFER_OVERFLOW_ERROR&&U_FAILURE(status)) throw std::runtime_error(u_errorName(status));
    status=U_ZERO_ERROR;
    std::vector<UChar> unicode(static_cast<size_t>(count)+1);
    count=ucnv_toUChars(input.value,unicode.data(),static_cast<int32_t>(unicode.size()),
                       bytes.data(),static_cast<int32_t>(bytes.size()),&status);
    if(U_FAILURE(status)) throw std::runtime_error(u_errorName(status));
    status=U_ZERO_ERROR;
    auto length=ucnv_fromUChars(output.value,nullptr,0,unicode.data(),count,&status);
    if(status!=U_BUFFER_OVERFLOW_ERROR&&U_FAILURE(status)) throw std::runtime_error(u_errorName(status));
    status=U_ZERO_ERROR;
    std::string result(static_cast<size_t>(length),'\0');
    ucnv_fromUChars(output.value,result.data(),length,unicode.data(),count,&status);
    if(U_FAILURE(status)) throw std::runtime_error(u_errorName(status));
    return result;
}
void append(std::string &out, uint32_t cp) {
    if (cp < 0x80)
        out += static_cast<char>(cp);
    else if (cp < 0x800) {
        out += static_cast<char>(0xc0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 63));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xe0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 63));
        out += static_cast<char>(0x80 | (cp & 63));
    } else {
        out += static_cast<char>(0xf0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 63));
        out += static_cast<char>(0x80 | ((cp >> 6) & 63));
        out += static_cast<char>(0x80 | (cp & 63));
    }
}
// Validate or transcode in one pass without allocating a scalar array for
// the entire file (one 32-bit entry per byte for ASCII input).
template<class Emit>
void visitCodepoints(const std::string &text,Emit emit) {
    for (size_t i = 0; i < text.size();) {
        unsigned char c = text[i++];
        uint32_t cp;
        unsigned n;
        if (c < 0x80) {
            cp = c;
            n = 0;
        } else if (c >= 0xc2 && c <= 0xdf) {
            cp = c & 31;
            n = 1;
        } else if (c >= 0xe0 && c <= 0xef) {
            cp = c & 15;
            n = 2;
        } else if (c >= 0xf0 && c <= 0xf4) {
            cp = c & 7;
            n = 3;
        } else
            throw std::runtime_error("Invalid UTF-8");
        if (i + n > text.size())
            throw std::runtime_error("Truncated UTF-8");
        for (unsigned j = 0; j < n; ++j) {
            unsigned char d = text[i++];
            if ((d & 0xc0) != 0x80)
                throw std::runtime_error("Invalid UTF-8 continuation");
            cp = (cp << 6) | (d & 63);
        }
        if ((n == 1 && cp < 0x80) || (n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000) || cp > 0x10ffff ||
            (cp >= 0xd800 && cp <= 0xdfff))
            throw std::runtime_error("Invalid Unicode scalar");
        emit(cp);
    }
}
void validateUtf8(const std::string &text) {
    visitCodepoints(text,[](uint32_t) {});
}
} // namespace
namespace TextEncoding {
std::string codecName(const std::string &encoding) { return converterName(encoding); }
bool scan(const ByteReader &read,uint64_t size,uint64_t start,const std::string &encoding,
          const std::function<bool(uint32_t,uint64_t,uint64_t)> &scalar,
          const std::function<bool()> &cancel,std::string &error,bool editorUtf8) {
    error.clear();
    try {
        if (!supported(encoding) || start > size) throw std::runtime_error("Invalid encoding or offset");
        Converter converter(converterName(encoding));
        const bool rawUtf8 = editorUtf8 && converterName(encoding) == "UTF-8";
        std::string pending;
        uint64_t cursor = start, base = start;
        while (cursor < size || !pending.empty()) {
            if (cancel && cancel()) throw std::runtime_error("Cancelled");
            if (cursor < size) {
                std::string bytes;
                if (!read(cursor,static_cast<size_t>(std::min<uint64_t>(65536,size-cursor)),bytes,error)) return false;
                if (bytes.empty()) throw std::runtime_error("Incomplete input");
                pending += bytes; cursor += bytes.size();
            }
            const char *p = pending.data(), *end = p+pending.size();
            while (p < end) {
                const char *first = p;
                UErrorCode status = U_ZERO_ERROR;
                auto cp = ucnv_getNextUChar(converter.value,&p,end,&status);
                if (status == U_TRUNCATED_CHAR_FOUND && cursor < size) {
                    p = first; ucnv_resetToUnicode(converter.value); break;
                }
                if (U_FAILURE(status)) {
                    if (!rawUtf8) throw std::runtime_error(u_errorName(status));
                    p = first+1; cp = 0xfffd; ucnv_resetToUnicode(converter.value);
                }
                if (!scalar(static_cast<uint32_t>(cp),base+(first-pending.data()),base+(p-pending.data()))) return true;
            }
            const auto consumed = static_cast<size_t>(p-pending.data());
            pending.erase(0,consumed); base += consumed;
            if (pending.size() > 16) throw std::runtime_error("Invalid character boundary");
        }
        return true;
    } catch (const std::exception &e) { error = encoding+": "+e.what(); return false; }
}
bool originalPosition(const std::string &bytes,const std::string &encoding,
                      size_t utf8,size_t &original,std::string &error) {
    size_t decoded = 0,result = 0;
    const bool ok = scan([&](uint64_t p,size_t n,std::string &part,std::string &) {
        part = bytes.substr(static_cast<size_t>(p),n); return true;
    },bytes.size(),0,encoding,[&](uint32_t cp,uint64_t begin,uint64_t end) {
        const size_t width = cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
        if (utf8 < decoded+width) { result = static_cast<size_t>(begin); return false; }
        decoded += width; result = static_cast<size_t>(end);
        return utf8 > decoded;
    },{},error);
    if (ok) original = result;
    return ok;
}
const std::vector<std::string> &choices() {
    static const std::vector<std::string> names={
        "UTF-8","UTF-8 BOM","UTF-16 LE","UTF-16 BE","UTF-32 LE","UTF-32 BE",
        "GB18030","GBK","Big5","Shift_JIS","EUC-JP","EUC-KR","Windows-1252","Windows-1251",
        "Latin-1","ISO-8859-2","ISO-8859-7","ISO-8859-9","KOI8-R","IBM437","IBM866",
        "UTF-16 LE (no BOM)","UTF-16 BE (no BOM)","UTF-32 LE (no BOM)","UTF-32 BE (no BOM)",
        "Windows-1250","Windows-1253","Windows-1254","Windows-1255","Windows-1256","Windows-1257","Windows-1258",
        "ISO-8859-3","ISO-8859-4","ISO-8859-5","ISO-8859-6","ISO-8859-8","ISO-8859-13","ISO-8859-14","ISO-8859-15",
        "IBM720","IBM737","IBM775","IBM850","IBM852","IBM855","IBM857","IBM858","IBM860","IBM861","IBM862",
        "IBM863","IBM865","IBM869","Windows-949","Windows-874","mac-cyrillic","KOI8-U"};
    return names;
}
bool supported(const std::string &name) {
    return std::find(choices().begin(),choices().end(),name)!=choices().end();
}
Detection detect(const std::string &bytes) {
    Detection result;
    const struct { const char *name; std::string bom; } boms[] = {
        {"UTF-32 LE",std::string("\xff\xfe\0\0",4)}, {"UTF-32 BE",std::string("\0\0\xfe\xff",4)},
        {"UTF-16 LE",std::string("\xff\xfe",2)}, {"UTF-16 BE",std::string("\xfe\xff",2)},
        {"UTF-8 BOM",std::string("\xef\xbb\xbf",3)}};
    for (const auto &b : boms) if (bytes.compare(0,b.bom.size(),b.bom) == 0) {
        result.encoding = b.name; return result;
    }
    // ASCII belongs to UTF-8 as well; zero bytes may indicate BOM-less UTF-16/32.
    if (bytes.find('\0') == std::string::npos) {
        try { validateUtf8(bytes); return result; } catch (const std::exception &) {}
    }
    try {
        initializeIcuData();
        UErrorCode status = U_ZERO_ERROR;
        std::unique_ptr<UCharsetDetector,decltype(&ucsdet_close)> detector(ucsdet_open(&status),ucsdet_close);
        if (U_FAILURE(status) || !detector) throw std::runtime_error(u_errorName(status));
        // A fixed prefix bounds detector work. Each candidate must decode the entire file.
        const auto sampleSize = static_cast<int32_t>(std::min<size_t>(bytes.size(),256*1024));
        ucsdet_setText(detector.get(),bytes.data(),sampleSize,&status);
        int32_t count = 0;
        const auto **matches = ucsdet_detectAll(detector.get(),&count,&status);
        if (U_FAILURE(status)) throw std::runtime_error(u_errorName(status));
        for (int32_t i = 0; i < count && result.candidates.size() < 8; ++i) {
            std::string name = ucsdet_getName(matches[i],&status);
            const int score = ucsdet_getConfidence(matches[i],&status);
            if (name == "ISO-8859-1") name = "Windows-1252";
            if (name == "UTF-16LE") name = "UTF-16 LE (no BOM)";
            if (name == "UTF-16BE") name = "UTF-16 BE (no BOM)";
            if (name == "UTF-32LE") name = "UTF-32 LE (no BOM)";
            if (name == "UTF-32BE") name = "UTF-32 BE (no BOM)";
            if (!supported(name) || std::any_of(result.candidates.begin(),result.candidates.end(),
                [&](const Candidate &c) { return c.encoding == name; })) continue;
            // Strict conversion rejects structurally invalid guesses and mid-file failures.
            std::string decoded,error;
            if (decodeAs(bytes,name,decoded,error)) result.candidates.push_back({name,score});
        }
    } catch (const std::exception &) { /* Keep a reversible single-byte fallback. */ }
    result.uncertain = true; result.confidence = 0; result.encoding = "Latin-1";
    if (!result.candidates.empty() && result.candidates.front().confidence >= 50) {
        result.encoding = result.candidates.front().encoding;
        result.confidence = result.candidates.front().confidence;
    }
    // Even high confidence is not proof. Caller surfaces candidates for manual correction.
    return result;
}
bool decodeAs(const std::string &bytes,const std::string &encoding,std::string &text,std::string &error) {
    text.clear(); error.clear();
    try {
        if(!supported(encoding)) throw std::runtime_error("Unsupported encoding");
        const auto bom=bomFor(encoding);
        const auto input=!bom.empty()&&bytes.compare(0,bom.size(),bom)==0?bytes.substr(bom.size()):bytes;
        text=convert(input,converterName(encoding),"UTF-8");
        return true;
    } catch(const std::exception &e) { text.clear(); error=encoding+": "+e.what(); return false; }
}
bool decodeAvailable(const std::string &bytes,const std::string &encoding,std::string &text,
                     size_t &consumed,std::string &error) {
    text.clear(); consumed = 0; error.clear();
    try {
        if (!supported(encoding)) throw std::runtime_error("Unsupported encoding");
        checkSize(bytes.size());
        Converter converter(converterName(encoding));
        const char *cursor = bytes.data(), *end = cursor + bytes.size();
        while (cursor < end) {
            const char *start = cursor;
            UErrorCode status = U_ZERO_ERROR;
            const auto cp = ucnv_getNextUChar(converter.value,&cursor,end,&status);
            if (status == U_TRUNCATED_CHAR_FOUND) { consumed = static_cast<size_t>(start-bytes.data()); return true; }
            if (U_FAILURE(status)) throw std::runtime_error(u_errorName(status));
            append(text,static_cast<uint32_t>(cp));
            consumed = static_cast<size_t>(cursor-bytes.data());
        }
        return true;
    } catch (const std::exception &e) {
        text.clear(); consumed = 0; error = encoding+": "+e.what(); return false;
    }
}
bool decode(const std::string &bytes, std::string &text, std::string &encoding, std::string &error) {
    text.clear();
    error.clear();
    try {
        const auto byte = [&](size_t i) { return static_cast<unsigned char>(bytes[i]); };
        if(bytes.size()>=4&&(bytes.compare(0,4,std::string("\xff\xfe\0\0",4))==0||
                              bytes.compare(0,4,std::string("\0\0\xfe\xff",4))==0)) {
            encoding=byte(0)==0xff?"UTF-32 LE":"UTF-32 BE";
            return decodeAs(bytes,encoding,text,error);
        }
        if (bytes.size() >= 2 &&
            ((byte(0) == 0xff && byte(1) == 0xfe) || (byte(0) == 0xfe && byte(1) == 0xff))) {
            const bool le = byte(0) == 0xff;
            encoding = le ? "UTF-16 LE" : "UTF-16 BE";
            if (bytes.size() % 2)
                throw std::runtime_error("Odd UTF-16 byte length");
            auto unit = [&](size_t i) -> uint32_t {
                return le ? byte(i) | (byte(i + 1) << 8) : (byte(i) << 8) | byte(i + 1);
            };
            for (size_t i = 2; i < bytes.size(); i += 2) {
                uint32_t cp = unit(i);
                if (cp >= 0xd800 && cp <= 0xdbff) {
                    if (i + 3 >= bytes.size())
                        throw std::runtime_error("Truncated UTF-16 surrogate");
                    uint32_t lo = unit(i + 2);
                    if (lo < 0xdc00 || lo > 0xdfff)
                        throw std::runtime_error("Invalid UTF-16 surrogate");
                    cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
                    i += 2;
                } else if (cp >= 0xdc00 && cp <= 0xdfff)
                    throw std::runtime_error("Unpaired UTF-16 surrogate");
                append(text, cp);
            }
            return true;
        }
        const bool bom = bytes.size() >= 3 && byte(0) == 0xef && byte(1) == 0xbb && byte(2) == 0xbf;
        text = bom ? bytes.substr(3) : bytes;
        encoding = bom ? "UTF-8 BOM" : "UTF-8";
        try {
            validateUtf8(text);
        } catch (...) {
            if (bom)
                throw;
            encoding = detect(bytes).encoding;
            return decodeAs(bytes,encoding,text,error);
        }
        if (!bom && bytes.find('\0') != std::string::npos) {
            encoding = detect(bytes).encoding;
            return decodeAs(bytes,encoding,text,error);
        }
        return true;
    } catch (const std::exception &e) {
        error = e.what();
        text.clear();
        return false;
    }
}
bool encode(const std::string &text, const std::string &encoding, std::string &bytes, std::string &error) {
    bytes.clear();
    error.clear();
    try {
        if (encoding == "UTF-8" || encoding == "UTF-8 BOM") {
            validateUtf8(text);
            bytes = (encoding == "UTF-8 BOM" ? "\xef\xbb\xbf" : "") + text;
            return true;
        }
        if (encoding == "Latin-1") {
            visitCodepoints(text,[&](uint32_t cp) {
                if (cp > 255)
                    throw std::runtime_error(
                        "Character cannot be represented in Latin-1; choose UTF-8 or UTF-16");
                bytes += static_cast<char>(cp);
            });
            return true;
        }
        if (encoding != "UTF-16 LE" && encoding != "UTF-16 BE") {
            validateUtf8(text);
            if(!supported(encoding)) throw std::runtime_error("Unsupported encoding");
            bytes=convert(text,"UTF-8",converterName(encoding));
            if(encoding=="UTF-32 LE"||encoding=="UTF-32 BE") bytes=bomFor(encoding)+bytes;
            return true;
        }
        const bool le = encoding == "UTF-16 LE";
        bytes = le ? "\xff\xfe" : "\xfe\xff";
        auto unit = [&](uint32_t cp) {
            bytes += static_cast<char>(le ? cp & 255 : cp >> 8);
            bytes += static_cast<char>(le ? cp >> 8 : cp & 255);
        };
        visitCodepoints(text,[&](uint32_t cp) {
            if (cp < 0x10000)
                unit(cp);
            else {
                cp -= 0x10000;
                unit(0xd800 + (cp >> 10));
                unit(0xdc00 + (cp & 1023));
            }
        });
        return true;
    } catch (const std::exception &e) {
        error = e.what();
        bytes.clear();
        return false;
    }
}
bool encodeEditorText(const std::string &text,const std::string &encoding,std::string &bytes,std::string &error) {
    if (encoding != "UTF-8" && encoding != "UTF-8 BOM") return encode(text,encoding,bytes,error);
    bytes.clear(); error.clear();
    try {
        bytes = (encoding == "UTF-8 BOM" ? "\xef\xbb\xbf" : "")+text;
        return true;
    } catch (const std::exception &e) { bytes.clear(); error = e.what(); return false; }
}
} // namespace TextEncoding

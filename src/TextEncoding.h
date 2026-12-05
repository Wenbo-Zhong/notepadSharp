#pragma once
#include <string>
#include <vector>
#include <functional>
#include <cstdint>
namespace TextEncoding {
struct Candidate { std::string encoding; int confidence = 0; };
struct Detection {
    std::string encoding = "UTF-8";
    std::vector<Candidate> candidates;
    bool uncertain = false;
    int confidence = 100;
};
// Detection is heuristic without a BOM. Always keep manual decoding available.
Detection detect(const std::string &bytes);
bool decode(const std::string &bytes, std::string &text, std::string &encoding, std::string &error);
bool decodeAs(const std::string &bytes, const std::string &encoding, std::string &text, std::string &error);
// Decodes complete characters only. Trailing partial bytes remain with the caller.
// Unlike decodeAs, this never removes a BOM in the middle of a stream.
bool decodeAvailable(const std::string &bytes, const std::string &encoding, std::string &text,
                     size_t &consumed, std::string &error);
bool encode(const std::string &text, const std::string &encoding, std::string &bytes, std::string &error);
// Serialize a Scintilla document, preserving arbitrary binary bytes for UTF-8.
// Configuration validation and Unicode conversion continue to use strict encode.
bool encodeEditorText(const std::string &text,const std::string &encoding,std::string &bytes,std::string &error);
const std::vector<std::string> &choices();
bool supported(const std::string &encoding);
std::string codecName(const std::string &encoding);
using ByteReader = std::function<bool(uint64_t,size_t,std::string &,std::string &)>;
// Strict, bounded-memory scalar iteration. Callback false stops successfully.
// Editor coordinates may opt into treating malformed UTF-8 bytes as individual
// characters, matching Scintilla, without changing strict conversion behavior.
bool scan(const ByteReader &read,uint64_t size,uint64_t start,const std::string &encoding,
          const std::function<bool(uint32_t,uint64_t,uint64_t)> &scalar,
          const std::function<bool()> &cancel,std::string &error,bool editorUtf8 = false);
// Map decoded UTF-8 positions using original bytes, including legacy aliases
// that do not round-trip through the encoder. Interior positions round down.
bool originalPosition(const std::string &bytes,const std::string &encoding,
                      size_t utf8,size_t &original,std::string &error);
} // namespace TextEncoding

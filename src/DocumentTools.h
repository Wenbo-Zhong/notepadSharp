#pragma once
#include "ResourceLimits.h"
#include <string>
#include <functional>
namespace DocumentTools {
enum class Operation { Json, Xml, Base64Encode, Base64Decode, UrlEncode, UrlDecode, Sha256,
                       Javascript, Md5, Sha1, Sha3, Crc32, Sha512 };
struct MarkdownOptions {
    ResourceLimits resources;
    // Host callbacks return trusted markup; document HTML is never passed through.
    std::function<std::string(const std::string &,const std::string &)> image;
    std::function<std::string(const std::string &,bool)> math;
};
bool transform(Operation operation, const std::string &input, int indent,
                std::string &output, std::string &error,const ResourceLimits &limits = {});
bool markdown(const std::string &input, std::string &html, std::string &error,
              const MarkdownOptions &options = {});
std::string escapeHtml(const std::string &text);
}

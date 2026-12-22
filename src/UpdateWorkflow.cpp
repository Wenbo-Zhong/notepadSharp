#include "UpdateWorkflow.h"
#include "pugixml.hpp"
#include "sha256.h"
#include <curl/curl.h>
#include <charconv>
#include <algorithm>
#include <cctype>

namespace {
bool safeUrl(const std::string &value,const std::string &scheme) {
    if (value.compare(0,scheme.size(),scheme) || value.size() <= scheme.size()) return false;
    const auto hostEnd = value.find('/',scheme.size());
    const auto host = value.substr(scheme.size(),hostEnd-scheme.size());
    return !host.empty() && host.find('@') == std::string::npos &&
        std::none_of(value.begin(),value.end(),[](unsigned char c) { return c <= 32 || c == 127 || c == '\\'; });
}
bool version(const std::string &text,std::array<uint64_t,3> &value) {
    size_t begin = 0;
    for (size_t i=0;i<3;++i) {
        const auto end = text.find('.',begin);
        const auto last = end == std::string::npos ? text.size() : end;
        if (last == begin || (i < 2) == (end == std::string::npos)) return false;
        const auto parsed = std::from_chars(text.data()+begin,text.data()+last,value[i]);
        if (parsed.ec != std::errc() || parsed.ptr != text.data()+last) return false;
        begin = last+1;
    }
    return true;
}
bool transfer(const std::string &url,const std::string &proxy,uint64_t limit,const FileByteSink &sink,
    DiskDocument::Progress &progress,std::string &error) {
    static const auto initialized = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (initialized != CURLE_OK) { error = "无法初始化更新网络连接。"; return false; }
    auto *curl = curl_easy_init();
    if (!curl) { error = "无法创建更新网络连接。"; return false; }
    struct Context { const FileByteSink &sink; DiskDocument::Progress &progress; uint64_t limit,used = 0; bool exceeded = false; };
    Context context{sink,progress,limit};
    curl_easy_setopt(curl,CURLOPT_URL,url.c_str());
    curl_easy_setopt(curl,CURLOPT_PROXY,proxy.c_str()); // Empty explicitly means direct, independent of environment.
    curl_easy_setopt(curl,CURLOPT_PROTOCOLS_STR,"https");
    curl_easy_setopt(curl,CURLOPT_REDIR_PROTOCOLS_STR,"https");
    curl_easy_setopt(curl,CURLOPT_FOLLOWLOCATION,1L);
    curl_easy_setopt(curl,CURLOPT_MAXREDIRS,5L);
    curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT,15L);
    curl_easy_setopt(curl,CURLOPT_TIMEOUT,600L);
    curl_easy_setopt(curl,CURLOPT_LOW_SPEED_LIMIT,1024L);
    curl_easy_setopt(curl,CURLOPT_LOW_SPEED_TIME,30L);
    curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(curl,CURLOPT_FAILONERROR,1L);
    curl_easy_setopt(curl,CURLOPT_USERAGENT,"NotepadSharp-updater");
    curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,+[](char *data,size_t size,size_t count,void *opaque)->size_t {
        auto &c = *static_cast<Context *>(opaque);
        if (size && count > SIZE_MAX/size) return 0;
        const auto n = size*count;
        if (n > c.limit-c.used) { c.exceeded = true; return 0; }
        if (c.progress.cancel || !c.sink(data,n)) return 0;
        c.used += n; c.progress.bytes = c.used; return n;
    });
    curl_easy_setopt(curl,CURLOPT_WRITEDATA,&context);
    curl_easy_setopt(curl,CURLOPT_NOPROGRESS,0L);
    curl_easy_setopt(curl,CURLOPT_XFERINFOFUNCTION,+[](void *opaque,curl_off_t,curl_off_t,curl_off_t,curl_off_t)->int {
        return static_cast<Context *>(opaque)->progress.cancel ? 1 : 0;
    });
    curl_easy_setopt(curl,CURLOPT_XFERINFODATA,&context);
    const auto result = curl_easy_perform(curl);
    long status = 0; curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);
    curl_easy_cleanup(curl);
    if (result == CURLE_OK) return true;
    if (error.empty()) error = progress.cancel ? "更新操作已取消。" : context.exceeded ?
        "更新文件超过下载限额。" : status == 404 ? "该更新资源尚未发布（HTTP 404）。" :
        std::string("更新下载失败：")+curl_easy_strerror(result);
    return false;
}
}
UpdateClient::UpdateClient(Transport transport) : transport_(transport ? std::move(transport) : transfer) {}
std::string UpdateClient::platform() {
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#else
    return "linux";
#endif
}
std::string UpdateClient::architecture() {
#if defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    return "x64";
#else
    return "unsupported";
#endif
}
bool UpdateClient::validProxy(const std::string &proxy) {
    return proxy.empty() || safeUrl(proxy,"http://") || safeUrl(proxy,"https://");
}
bool UpdateClient::parse(const std::string &xml,const std::string &current,const std::string &platform,
    const std::string &architecture,UpdateRelease &release,std::string &error) {
    error.clear();
    pugi::xml_document doc;
    if (xml.size() > 65536 || !doc.load_buffer(xml.data(),xml.size())) { error = "更新清单格式无效。"; return false; }
    const auto root = doc.child("NotepadSharpUpdate");
    std::array<uint64_t,3> ours{},next{};
    UpdateRelease candidate; candidate.version = root.attribute("version").value();
    if (!root || !version(current,ours) || !version(candidate.version,next)) { error = "更新版本号无效。"; return false; }
    candidate.available = next > ours;
    if (!candidate.available) { release = candidate; return true; }
    for (auto asset : root.children("Package")) {
        if (platform != asset.attribute("platform").value() || architecture != asset.attribute("architecture").value()) continue;
        if (!candidate.url.empty()) { error = "更新清单含重复平台安装包。"; return false; }
        candidate.url = asset.attribute("url").value(); candidate.sha256 = asset.attribute("sha256").value();
        candidate.extension = asset.attribute("extension").value();
        const std::string bytes = asset.attribute("bytes").value();
        const auto parsed = std::from_chars(bytes.data(),bytes.data()+bytes.size(),candidate.bytes);
        if (!safeUrl(candidate.url,"https://") || parsed.ec != std::errc() || parsed.ptr != bytes.data()+bytes.size() ||
            !candidate.bytes || candidate.bytes > PackageLimit || candidate.sha256.size() != 64 ||
            !std::all_of(candidate.sha256.begin(),candidate.sha256.end(),[](char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
            }) || (candidate.extension != ".zip" && candidate.extension != ".dmg" && candidate.extension != ".exe" &&
                candidate.extension != ".tar.gz")) { error = "更新安装包地址、大小或校验信息无效。"; return false; }
    }
    if (candidate.url.empty()) { error = "新版本尚未提供当前系统和架构的安装包。"; return false; }
    release = std::move(candidate); return true;
}
bool UpdateClient::check(const std::string &manifest,const std::string &proxy,const std::string &current,
    UpdateRelease &release,DiskDocument::Progress &progress,std::string &error) const {
    error.clear();
    if (!safeUrl(manifest,"https://") || !validProxy(proxy)) { error = "更新地址或代理格式无效。"; return false; }
    std::string xml;
    if (!transport_(manifest,proxy,65536,[&](const char *p,size_t n) {
        if (progress.cancel || n > 65536-xml.size()) { error = "更新清单超过限额或已取消。"; return false; }
        xml.append(p,n); return true;
    },progress,error)) return false;
    if (progress.cancel) { error = "检查更新已取消。"; return false; }
    return parse(xml,current,platform(),architecture(),release,error);
}
bool UpdateClient::download(const UpdateRelease &release,const std::string &proxy,const std::string &target,
    DiskDocument::Progress &progress,std::string &error) const {
    error.clear();
    if (!release.available || !safeUrl(release.url,"https://") || !validProxy(proxy) ||
        !release.bytes || release.bytes > PackageLimit) { error = "更新安装包信息无效。"; return false; }
    return writeStreamAtomic(target,[&](const FileByteSink &sink,std::string &failure) {
        SHA256 hash; uint64_t count = 0;
        if (!transport_(release.url,proxy,release.bytes,[&](const char *p,size_t n) {
            if (progress.cancel || n > release.bytes-count || !sink(p,n)) return false;
            hash.add(p,n); count += n; return true;
        },progress,failure)) return false;
        if (progress.cancel) { failure = "更新下载已取消。"; return false; }
        if (count != release.bytes || hash.getHash() != release.sha256) {
            failure = "更新安装包大小或 SHA-256 校验失败，文件未保留。"; return false;
        }
        return true;
    },{},error);
}

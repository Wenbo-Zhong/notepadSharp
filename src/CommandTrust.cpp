#include "CommandTrust.h"
#include "AtomicFile.h"
#include "hmac.h"
#include "sha256.h"
#include <algorithm>
#include <fstream>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <unistd.h>
#include <uuid/uuid.h>
#endif

namespace {
std::string machineKey() {
#ifdef _WIN32
    char guid[256] = {};
    DWORD size = sizeof(guid),type = 0;
    if (RegGetValueA(HKEY_LOCAL_MACHINE,"SOFTWARE\\Microsoft\\Cryptography","MachineGuid",
        RRF_RT_REG_SZ|RRF_SUBKEY_WOW6464KEY,&type,guid,&size) != ERROR_SUCCESS) return {};
    return guid;
#elif defined(__APPLE__)
    uuid_t id;
    const timespec timeout{1,0};
    if (gethostuuid(id,&timeout) != 0) return {};
    char text[37]; uuid_unparse_lower(id,text); return text;
#else
    for (const auto *path : {"/etc/machine-id","/var/lib/dbus/machine-id"}) {
        std::ifstream in(path); std::string id;
        if (std::getline(in,id) && !id.empty() && id.size() <= 256) return id;
    }
    return {};
#endif
}
std::string record(const std::string &digest) {
    return "NotepadSharpCommandTrust1\n"+digest+"\n";
}
}
namespace CommandTrust {
std::string signature(const std::string &bytes) {
    static const auto key = machineKey();
    return key.empty() ? std::string() : hmac<SHA256>(bytes,key);
}
bool verify(const std::string &path,const std::string &loadedSignature,size_t limit,std::string &error) {
    std::string bytes,stored;
    if (loadedSignature.empty() || !readFileBounded(path,limit,bytes,error) ||
        signature(bytes) != loadedSignature ||
        !readFileBounded(path+".hmac",256,stored,error) || stored != record(loadedSignature)) {
        error = "保存的命令配置尚未确认、已被修改或不属于本机。请核对打开的只读文件，再选择「运行 → 确认宏与工具配置」。\n"+path;
        return false;
    }
    error.clear(); return true;
}
bool approvalRecord(const std::string &reviewedBytes,std::string &bytes,std::string &error) {
    const auto digest = signature(reviewedBytes);
    if (digest.empty()) { error = "无法取得本机标识，未确认命令配置。"; return false; }
    bytes = record(digest); error.clear(); return true;
}
bool approve(const std::string &path,const std::string &reviewedBytes,std::string &error) {
    std::string current,approval;
    if (!approvalRecord(reviewedBytes,approval,error)) return false;
    if (!readFileBounded(path,reviewedBytes.size()+1,current,error)) return false;
    if (current != reviewedBytes) { error = "命令配置已发生变化，请重新打开并核对。"; return false; }
    if (!writeFileAtomic(path+".hmac",approval,error)) return false;
    return verify(path,signature(reviewedBytes),reviewedBytes.size()+1,error);
}
}

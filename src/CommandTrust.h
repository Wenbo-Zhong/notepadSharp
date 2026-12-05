#pragma once
#include <cstddef>
#include <string>

// Bind both the on-disk configuration and the parsed in-memory commands to the
// machine on which the user reviewed them. This is integrity checking, not a
// secret-key boundary against other processes running as the same user.
namespace CommandTrust {
std::string signature(const std::string &bytes);
bool approvalRecord(const std::string &reviewedBytes,std::string &bytes,std::string &error);
bool verify(const std::string &path,const std::string &loadedSignature,size_t limit,std::string &error);
bool approve(const std::string &path,const std::string &reviewedBytes,std::string &error);
}

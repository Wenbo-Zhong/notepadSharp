#pragma once
#include <string>
#include <functional>
#include <cstddef>
#include <cstdint>
bool readFileBounded(const std::string &path,size_t limit,std::string &bytes,std::string &error);
// Replaces a regular file only if its bytes still equal the reviewed snapshot.
// Writes an exclusive sibling temporary file, preserves permissions, and atomically renames it.
bool replaceFileChecked(const std::string &path, const std::string &expected,
                        const std::string &replacement, std::string &error);
// Creates or atomically replaces a regular file; refuses symlinks and concurrent changes.
bool writeFileAtomic(const std::string &path, const std::string &bytes, std::string &error);
// Publishes a new file only; fails atomically if any target already exists.
bool createFileExclusive(const std::string &path, const std::string &bytes, std::string &error);
using FileByteSink = std::function<bool(const char *, size_t)>;
using FileStreamWriter = std::function<bool(const FileByteSink &, std::string &)>;
// No validator: exclusively creates a new target. With a validator: validates before
// and after streaming, preserves permissions and replaces an existing regular file.
bool writeStreamAtomic(const std::string &path, const FileStreamWriter &writer,
                       const std::function<bool()> &validator, std::string &error);
// Appends to a private regular swap file at the exact expected length and flushes.
bool appendFileDurable(const std::string &path,uint64_t expectedSize,
                       const std::string &bytes,std::string &error);
bool renameFileChecked(const std::string &source,const std::string &target,
                       const std::string &expected,std::string &error);
bool trashFileChecked(const std::string &path,const std::string &expected,std::string &error,
                      std::string *trashedPath = nullptr);
// Streaming validation for disk documents; target publication remains exclusive.
bool renameFileValidated(const std::string &source,const std::string &target,
                         const std::function<bool(const std::string &)> &validator,std::string &error);
bool trashFileValidated(const std::string &path,const std::function<bool()> &validator,std::string &error,
                        std::string *trashedPath = nullptr);

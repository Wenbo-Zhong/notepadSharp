#pragma once
#include <string>
// Uses the operating system's recoverable trash operation; never unlinks the file.
bool platformTrash(const std::string &path,std::string &error,std::string *trashedPath = nullptr);

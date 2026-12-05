#pragma once
#include <string>
#include <vector>

const std::string &bundledFunctionRule(const std::string &language);
// Exact shipped filename lookup for overrideMap references, without language aliases.
const std::string &bundledFunctionFile(const std::string &filename);
std::vector<std::string> bundledFunctionLanguages();

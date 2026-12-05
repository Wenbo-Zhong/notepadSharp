#pragma once
#include "Comparison.h"
#include <functional>
#include <string_view>
struct DiffLine { size_t start = 0,end = 0; std::string_view key; };
// Keys may be original line strings or stable SHA-256 records of disk-decoded lines.
bool compareLines(const std::vector<DiffLine> &left,const std::vector<DiffLine> &right,size_t leftEnd,size_t rightEnd,
                  std::vector<DiffHunk> &hunks,std::string &error,const std::function<bool()> &cancel = {},
                  const ResourceLimits &limits = {});

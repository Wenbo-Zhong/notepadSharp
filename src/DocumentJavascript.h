#pragma once
#include "ResourceLimits.h"
#include <string>
namespace DocumentJavascript {
bool format(const std::string &input, int indent, std::string &output, std::string &error,const ResourceLimits &limits = {});
bool math(const std::string &input, bool display, std::string &svg, std::string &error,const ResourceLimits &limits = {});
}

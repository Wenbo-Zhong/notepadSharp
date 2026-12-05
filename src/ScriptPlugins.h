#pragma once
#include <string>
#include <vector>
struct ScriptPlugin { std::string name, source; };
struct ScriptInput {
    std::string text, path;
    size_t start = 0, end = 0;
};
struct ScriptResult : ScriptInput {
    std::string output, error;
    bool success = false;
};
bool validateScriptPlugins(const std::vector<ScriptPlugin> &plugins);
bool loadScriptPlugins(const std::string &path, std::vector<ScriptPlugin> &plugins);
bool saveScriptPlugins(const std::string &path, const std::vector<ScriptPlugin> &plugins);
ScriptResult runScriptPlugin(const std::string &source, const ScriptInput &input);

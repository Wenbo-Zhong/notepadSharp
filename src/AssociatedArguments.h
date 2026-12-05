#pragma once
#include <string>
#include <vector>

struct AssociatedApplicationFields {
    std::string target,localFile,name,icon,desktopFile;
};

// Expand the desktop-entry Exec fields once, keeping each argument independent.
inline bool associatedApplicationArguments(const std::vector<std::string> &command,
    const AssociatedApplicationFields &fields,const std::vector<std::string> &extra,
    std::vector<std::string> &argv,std::string &error) {
    argv.clear(); error.clear(); bool inserted = false;
    for (const auto &value : command) {
        if (value == "%i") {
            if (!fields.icon.empty()) argv.insert(argv.end(),{"--icon",fields.icon});
            continue;
        }
        std::string expanded; bool removed = false;
        for (size_t n = 0;n < value.size();++n) {
            if (value[n] != '%') { expanded += value[n]; continue; }
            if (++n == value.size()) { error = "默认关联命令包含不完整的桌面字段。"; return false; }
            const auto field = value[n];
            if (field == '%') expanded += '%';
            else if (field == 'c') expanded += fields.name;
            else if (field == 'k') expanded += fields.desktopFile;
            else if (field == 'd' || field == 'D' || field == 'n' || field == 'N' || field == 'v' || field == 'm')
                removed = true;
            else if (field == 'f' || field == 'F' || field == 'u' || field == 'U') {
                if (inserted || ((field == 'F' || field == 'U') && value.size() != 2)) {
                    error = "默认关联命令的文件字段无效。"; return false;
                }
                const auto &target = field == 'f' || field == 'F' ? fields.localFile : fields.target;
                if (target.empty()) { error = "默认关联程序只接受本地文件，无法打开此网址。"; return false; }
                expanded += target; inserted = true;
            } else { error = "默认关联命令包含无效的桌面字段：%"+std::string(1,field); return false; }
        }
        if (!removed || !expanded.empty()) argv.push_back(std::move(expanded));
    }
    if (argv.empty() || argv.front().empty()) { error = "默认关联命令没有可执行程序。"; return false; }
    if (!inserted) argv.push_back(fields.target);
    argv.insert(argv.end(),extra.begin(),extra.end());
    return true;
}

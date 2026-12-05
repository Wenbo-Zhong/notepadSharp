#pragma once
#include <string>
#include <cstddef>

struct ConfigurationPublication {
    std::string path,previous,replacement;
    bool existed = false,published = false;
    bool prepare(const std::string &target,const std::string &bytes,size_t budget,std::string &error);
    bool publish(std::string &error);
    bool rollback(std::string &error);
};

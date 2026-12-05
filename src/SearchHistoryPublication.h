#pragma once
#include "SearchHistory.h"
#include "ConfigurationPublication.h"

// Review a valid prior file, publish against its exact bytes, then commit or roll back.
struct SearchHistoryPublication : ConfigurationPublication {
    bool prepare(const std::string &target,const SearchHistory &candidate,std::string &error);
};

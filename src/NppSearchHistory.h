#pragma once
#include "SearchHistory.h"
#include "pugixml.hpp"

bool readNppSearchHistory(pugi::xml_node node,SearchHistory &history,size_t &translated,std::string &error);

#include "SearchHistoryPublication.h"

bool SearchHistoryPublication::prepare(const std::string &target,const SearchHistory &candidate,std::string &error) {
    SearchHistoryPublication next; std::string bytes;
    if (!serializeSearchHistory(candidate,bytes,error) ||
        !next.ConfigurationPublication::prepare(target,bytes,2*1024*1024,error)) return false;
    SearchHistory previousHistory;
    if (next.existed && !parseSearchHistory(next.previous,previousHistory)) {
        error = "现有搜索历史损坏，已保留原文件；请先通过查找窗口清空历史。"; return false;
    }
    if (published) { error = "搜索历史迁移事务尚未结束。"; return false; }
    *this = std::move(next); return true;
}

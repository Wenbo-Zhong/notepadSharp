#pragma once
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#ifdef __linux__
#include <fcntl.h>
#endif
#endif

struct SummaryFileTimes {
    bool exists = false;
    std::string created,modified;
};
inline std::string summaryLocalTime(std::time_t seconds) {
    std::tm time{};
#ifdef _WIN32
    if (localtime_s(&time,&seconds)) return {};
    SYSTEMTIME local{};
    local.wYear = static_cast<WORD>(time.tm_year+1900); local.wMonth = static_cast<WORD>(time.tm_mon+1);
    local.wDay = static_cast<WORD>(time.tm_mday); local.wDayOfWeek = static_cast<WORD>(time.tm_wday);
    local.wHour = static_cast<WORD>(time.tm_hour); local.wMinute = static_cast<WORD>(time.tm_min);
    local.wSecond = static_cast<WORD>(time.tm_sec);
    const auto dateCount = GetDateFormatW(LOCALE_USER_DEFAULT,0,&local,nullptr,nullptr,0);
    const auto timeCount = GetTimeFormatW(LOCALE_USER_DEFAULT,0,&local,nullptr,nullptr,0);
    if (!dateCount || !timeCount) return {};
    std::wstring date(dateCount,L'\0'),clock(timeCount,L'\0');
    if (!GetDateFormatW(LOCALE_USER_DEFAULT,0,&local,nullptr,date.data(),dateCount) ||
        !GetTimeFormatW(LOCALE_USER_DEFAULT,0,&local,nullptr,clock.data(),timeCount)) return {};
    date.resize(dateCount-1); clock.resize(timeCount-1);
    const auto wide = date+L" "+clock;
    const auto count = WideCharToMultiByte(CP_UTF8,0,wide.data(),static_cast<int>(wide.size()),nullptr,0,nullptr,nullptr);
    if (!count) return {};
    std::string result(count,'\0');
    if (!WideCharToMultiByte(CP_UTF8,0,wide.data(),static_cast<int>(wide.size()),result.data(),count,nullptr,nullptr)) return {};
    return result;
#else
    if (!localtime_r(&seconds,&time)) return {};
    std::ostringstream output;
    try { output.imbue(std::locale("")); } catch (const std::runtime_error &) {}
    output << std::put_time(&time,"%x %X");
    return output.str();
#endif
}
inline SummaryFileTimes summaryFileTimes(const std::string &path) {
    SummaryFileTimes result;
    if (path.empty()) return result;
    const auto file = std::filesystem::u8path(path);
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if (!GetFileAttributesExW(file.c_str(),GetFileExInfoStandard,&attributes) ||
        (attributes.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) return result;
    const auto seconds = [](const FILETIME &time) {
        ULARGE_INTEGER value; value.LowPart = time.dwLowDateTime; value.HighPart = time.dwHighDateTime;
        return static_cast<std::time_t>(value.QuadPart/10000000ULL-11644473600ULL);
    };
    result.created = summaryLocalTime(seconds(attributes.ftCreationTime));
    result.modified = summaryLocalTime(seconds(attributes.ftLastWriteTime));
#else
    struct stat attributes{};
    if (::stat(file.c_str(),&attributes) || !S_ISREG(attributes.st_mode)) return result;
    result.modified = summaryLocalTime(attributes.st_mtime);
#ifdef __APPLE__
    result.created = summaryLocalTime(attributes.st_birthtimespec.tv_sec);
#elif defined(__linux__) && defined(STATX_BTIME)
    struct statx extended{};
    if (!::statx(AT_FDCWD,file.c_str(),0,STATX_BTIME,&extended) && (extended.stx_mask&STATX_BTIME))
        result.created = summaryLocalTime(extended.stx_btime.tv_sec);
#endif
#endif
    result.exists = true;
    return result;
}

#include "IcuData.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif
#include <unicode/udata.h>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <vector>

void initializeIcuData() {
    static std::once_flag once;
    std::call_once(once, [] {
        static std::vector<std::max_align_t> storage;
        const void *data = nullptr;
        size_t size = 0;
#ifdef _WIN32
        const auto module = GetModuleHandleW(nullptr);
        const auto resource = FindResourceW(module, MAKEINTRESOURCEW(901), RT_RCDATA);
        if (!resource) throw std::runtime_error("Embedded ICU Unicode data is missing");
        size = SizeofResource(module, resource);
        data = LockResource(LoadResource(module, resource));
#else
        std::filesystem::path executable;
#ifdef __APPLE__
        uint32_t length = 0; _NSGetExecutablePath(nullptr, &length);
        std::string path(length, '\0');
        if (_NSGetExecutablePath(path.data(), &length)) throw std::runtime_error("Cannot locate ICU data");
        executable = path.c_str();
#else
        std::vector<char> path(4096);
        const auto length = readlink("/proc/self/exe", path.data(), path.size());
        if (length < 0 || length == static_cast<ssize_t>(path.size())) throw std::runtime_error("Cannot locate ICU data");
        executable = std::string(path.data(), length);
#endif
        auto directory = executable.parent_path();
#ifdef __APPLE__
        // Console tests use data beside the executable; app bundles use Resources.
        if (directory.filename() == "MacOS") directory = directory.parent_path() / "Resources";
#endif
        std::ifstream stream(directory / "unicode" / "icudt78l.dat", std::ios::binary);
        std::string bytes((std::istreambuf_iterator<char>(stream)), {});
        size = bytes.size(); data = bytes.data();
#endif
        if (!data || size < 32) throw std::runtime_error("ICU Unicode data is missing or invalid");
        storage.resize((size + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
        std::memcpy(storage.data(), data, size);
        UErrorCode status = U_ZERO_ERROR;
        udata_setCommonData(storage.data(), &status);
        if (U_FAILURE(status)) throw std::runtime_error(u_errorName(status));
    });
}

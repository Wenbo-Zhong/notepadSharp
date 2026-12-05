#include "IcuRegex.h"
#include "IcuData.h"
#include "SearchWord.h"
#include <unicode/uregex.h>
#include <unicode/ustring.h>
#include <unicode/utext.h>
#include <unicode/uchar.h>
#include <stdexcept>
#include <algorithm>

namespace {
void check(UErrorCode status) {
    if (U_FAILURE(status))
        throw std::runtime_error(u_errorName(status));
}
std::u16string utf16(const std::string &text) {
    UErrorCode status = U_ZERO_ERROR;
    int32_t length = 0;
    u_strFromUTF8(nullptr, 0, &length, text.data(), static_cast<int32_t>(text.size()), &status);
    if (status != U_BUFFER_OVERFLOW_ERROR)
        check(status);
    status = U_ZERO_ERROR;
    std::u16string result(length, 0);
    u_strFromUTF8(reinterpret_cast<UChar *>(result.data()), length, nullptr, text.data(),
                  static_cast<int32_t>(text.size()), &status);
    check(status);
    return result;
}
bool word(UChar32 cp) {
    return searchIcuWord(cp);
}
} // namespace
struct IcuRegex::Impl {
    URegularExpression *regex = nullptr;
    std::string text;
    int64_t bound = -1;
    std::vector<std::pair<std::wstring, int>> names;
    std::function<bool()> cancelled;
    ~Impl() {
        if (regex)
            uregex_close(regex);
    }
};
IcuRegex::IcuRegex(const std::string &pattern, bool matchCase, bool dotAll)
    : impl_(std::make_unique<Impl>()) {
    initializeIcuData();
    auto source = utf16(pattern);
    UErrorCode status = U_ZERO_ERROR;
    UParseError error{};
    const uint32_t flags = UREGEX_MULTILINE | UREGEX_ERROR_ON_UNKNOWN_ESCAPES |
                           (matchCase ? 0 : UREGEX_CASE_INSENSITIVE) | (dotAll ? UREGEX_DOTALL : 0);
    impl_->regex = uregex_open(reinterpret_cast<const UChar *>(source.data()),
                               static_cast<int32_t>(source.size()), flags, &error, &status);
    if (U_FAILURE(status))
        throw std::runtime_error(std::string(u_errorName(status)) + " at UTF-16 offset " +
                                 std::to_string(error.offset));
    uregex_setTimeLimit(impl_->regex, 2000, &status);
    uregex_setStackLimit(impl_->regex, 8 * 1024 * 1024, &status);
    check(status);
    for (size_t i = 0; (i = source.find(u"(?<", i)) != std::u16string::npos; ++i) {
        const auto end = source.find(u'>', i + 3);
        if (end == std::u16string::npos)
            break;
        const auto name = source.substr(i + 3, end - i - 3);
        UErrorCode local = U_ZERO_ERROR;
        const int group =
            uregex_groupNumberFromName(impl_->regex, reinterpret_cast<const UChar *>(name.data()),
                                       static_cast<int32_t>(name.size()), &local);
        if (U_SUCCESS(local) && group > 0)
            impl_->names.emplace_back(std::wstring(name.begin(), name.end()), group);
    }
}
IcuRegex::~IcuRegex() = default;
void IcuRegex::setBudget(int timeMs,size_t memoryBytes,const std::function<bool()> &cancelled) {
    impl_->cancelled = cancelled;
    UErrorCode status = U_ZERO_ERROR;
    uregex_setTimeLimit(impl_->regex,timeMs,&status);
    uregex_setStackLimit(impl_->regex,static_cast<int32_t>(std::min<size_t>(memoryBytes,INT32_MAX)),&status);
    uregex_setMatchCallback(impl_->regex,[](const void *context,int32_t) -> UBool {
        const auto &callback = static_cast<const Impl *>(context)->cancelled;
        return !callback || !callback();
    },impl_.get(),&status);
    uregex_setFindProgressCallback(impl_->regex,[](const void *context,int64_t) -> UBool {
        const auto &callback = static_cast<const Impl *>(context)->cancelled;
        return !callback || !callback();
    },impl_.get(),&status);
    check(status);
}
void IcuRegex::load(const std::string &text) {
    impl_->text = text;
    impl_->bound = -1;
}
bool IcuRegex::find(int64_t start, int64_t end, std::vector<std::pair<int64_t, int64_t>> &groups) {
    UErrorCode status = U_ZERO_ERROR;
    if (impl_->bound != end) {
        UText input = UTEXT_INITIALIZER;
        utext_openUTF8(&input, impl_->text.data(), end, &status);
        uregex_setUText(impl_->regex, &input, &status);
        utext_close(&input);
        check(status);
        impl_->bound = end;
    }
    const auto found = uregex_find64(impl_->regex, start, &status);
    check(status);
    if (!found)
        return false;
    groups.clear();
    const auto count = uregex_groupCount(impl_->regex, &status);
    for (int n = 0; n <= count; ++n) {
        const auto first = uregex_start64(impl_->regex, n, &status);
        const auto last = uregex_end64(impl_->regex, n, &status);
        groups.emplace_back(first, last);
    }
    check(status);
    return true;
}
bool IcuRegex::wholeWord(int64_t start, int64_t end) const {
    if (start == end)
        return false;
    UErrorCode status = U_ZERO_ERROR;
    UText text = UTEXT_INITIALIZER;
    utext_openUTF8(&text, impl_->text.data(), static_cast<int64_t>(impl_->text.size()), &status);
    const bool result = word(utext_next32From(&text, start)) && word(utext_previous32From(&text, end)) &&
                        !word(utext_previous32From(&text, start)) && !word(utext_next32From(&text, end));
    utext_close(&text);
    check(status);
    return result;
}
const std::vector<std::pair<std::wstring, int>> &IcuRegex::names() const { return impl_->names; }

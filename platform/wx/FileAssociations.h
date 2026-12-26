#pragma once

#ifdef _WIN32
#include "sha256.h"
#include <algorithm>
#include <string>
#include <vector>

namespace NotepadSharpAssociations {

inline std::wstring extension(std::wstring text) {
    const auto first = text.find_first_not_of(L" \t");
    if (first == std::wstring::npos) return {};
    text = text.substr(first,text.find_last_not_of(L" \t")-first+1);
    if (text.front() == L'.') text.erase(0,1);
    if (text.empty() || text.size() > 64) return {};
    for (auto &ch : text) {
        if (ch >= L'A' && ch <= L'Z') ch += L'a'-L'A';
        if (!((ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9') ||
              ch == L'_' || ch == L'-' || ch == L'+' || ch == L'#')) return {};
    }
    return L"."+text;
}

// Values are compared before any change. An empty name is only used under
// our own ProgID. Never replace an extension's default or a UserChoice value.
struct Entry {
    std::wstring key,name,value;
    bool marker = false; // OpenWithProgids uses an empty REG_NONE.
};
enum class State { Missing, Matching, Foreign, Error };
enum class Result { Success, Invalid, Conflict, Error, RollbackFailed };

class Association {
    std::wstring exe_,program_,capabilities_,app_;
public:
    explicit Association(const std::wstring &exe) : exe_(exe) {
        // Separate portable installations must not change one another's command.
        auto hash = SHA256{}(exe.data(),exe.size()*sizeof(wchar_t));
        app_ = L"NotepadSharp."+std::wstring(hash.begin(),hash.begin()+16);
        program_ = app_+L".Text";
        capabilities_ = L"Software\\NotepadSharp\\"+app_+L"\\Capabilities";
    }
    std::wstring index() const { return capabilities_+L"\\FileAssociations"; }
    Entry command() const {
        return {L"Software\\Classes\\"+program_+L"\\shell\\open\\command",L"",L"\""+exe_+L"\" -- \"%1\""};
    }
    Entry marker(const std::wstring &ext) const {
        return {L"Software\\Classes\\"+ext+L"\\OpenWithProgids",program_,L"",true};
    }
    Entry mapping(const std::wstring &ext) const { return {index(),ext,program_}; }
    Entry registration() const { return {L"Software\\RegisteredApplications",app_,capabilities_}; }

    template<class Store>
    Result change(Store &store,const std::wstring &input,bool add) const {
        const auto ext = extension(input);
        if (ext.empty() || exe_.empty() || exe_.find(L'"') != std::wstring::npos)
            return Result::Invalid;
        std::vector<Entry> edits;
        if (add) {
            edits = {command(),{L"Software\\Classes\\"+program_,L"",L"NotepadSharp Document"},
                     {capabilities_,L"ApplicationName",L"NotepadSharp"},
                     {capabilities_,L"ApplicationDescription",L"NotepadSharp Text Editor"},
                     registration(),marker(ext),mapping(ext)};
        } else {
            // Keep the ProgID command valid for any default the user has
            // independently selected in Windows.
            const auto owner = store.state(command());
            if (owner == State::Foreign) return Result::Conflict;
            if (owner == State::Error) return Result::Error;
            edits = {marker(ext),mapping(ext)};
            std::vector<std::wstring> names;
            if (!store.list(index(),names)) return Result::Error;
            if (names.size() == 1 && extension(names.front()) == ext) edits.push_back(registration());
        }
        std::vector<Entry> changes;
        for (const auto &edit : edits) {
            const auto state = store.state(edit);
            if (state == State::Foreign) return Result::Conflict;
            if (state == State::Error) return Result::Error;
            if (state == (add ? State::Missing : State::Matching)) changes.push_back(edit);
        }
        size_t done = 0;
        for (const auto &edit : changes) {
            if (!store.apply(edit,add)) {
                bool restored = true;
                while (done) if (!store.apply(changes[--done],!add)) restored = false;
                return restored ? Result::Error : Result::RollbackFailed;
            }
            ++done;
        }
        return Result::Success;
    }
};
} // namespace NotepadSharpAssociations
#endif

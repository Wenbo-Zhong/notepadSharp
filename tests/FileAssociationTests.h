#pragma once
#ifdef _WIN32
#include "FileAssociations.h"
#include <map>
#include <stdexcept>

inline void runFileAssociationTests() {
    using namespace NotepadSharpAssociations;
    const auto check = [](bool ok) {
        if (!ok) throw std::runtime_error("Windows file association policy failed");
    };
    // Only the value planner is exercised. No Windows registry APIs, shell
    // notifications or settings launches are involved.
    struct Memory {
        using Address = std::pair<std::wstring,std::wstring>;
        std::map<Address,std::pair<std::wstring,bool>> values;
        int failAt = -1;
        State state(const Entry &e) const {
            const auto it = values.find({e.key,e.name});
            if (it == values.end()) return State::Missing;
            return it->second == std::make_pair(e.value,e.marker) ? State::Matching : State::Foreign;
        }
        bool list(const std::wstring &key,std::vector<std::wstring> &names) const {
            for (const auto &row : values) if (row.first.first == key) names.push_back(row.first.second);
            return true;
        }
        bool apply(const Entry &e,bool add) {
            if (failAt-- == 0 || state(e) != (add ? State::Missing : State::Matching)) return false;
            if (add) values[{e.key,e.name}] = {e.value,e.marker};
            else values.erase({e.key,e.name});
            return true;
        }
    } db;
    const Association app(L"C:\\Editors\\中文 Folder\\notepadSharp.exe"),other(L"C:\\Other\\notepadSharp.exe");
    check(extension(L"  TxT ") == L".txt" && extension(L".C++") == L".c++");
    for (const auto &bad : {L"",L".",L"..cmd",L".txt\\shell",L"*.txt",L".x y",L"../x",L".x:y"})
        check(app.change(db,bad,true) == Result::Invalid);
    check(db.values.empty());
    check(app.command().value == L"\"C:\\Editors\\中文 Folder\\notepadSharp.exe\" -- \"%1\"");
    check(app.command().key != other.command().key);
    const Entry original{L"Software\\Classes\\.txt",L"",L"Existing"};
    const Entry sibling{app.marker(L".txt").key,L"Other.Text",L"",true};
    check(db.apply(original,true) && db.apply(sibling,true));
    const auto baseline = db.values;
    db.failAt = 6;
    check(app.change(db,L"txt",true) == Result::Error && db.values == baseline);
    check(app.change(db,L"txt",true) == Result::Success);
    check(db.state(app.registration()) == State::Matching && db.state(app.marker(L".txt")) == State::Matching);
    const auto added = db.values;
    check(app.change(db,L".TXT",true) == Result::Success && db.values == added);
    check(app.change(db,L".log",true) == Result::Success);
    check(app.change(db,L"txt",false) == Result::Success && db.state(app.registration()) == State::Matching);
    check(db.state(app.mapping(L".txt")) == State::Missing && db.state(app.marker(L".txt")) == State::Missing);
    const auto before = db.values;
    db.failAt = 1;
    check(app.change(db,L"log",false) == Result::Error && db.values == before);
    check(app.change(db,L"log",false) == Result::Success && db.state(app.registration()) == State::Missing);
    check(db.state(original) == State::Matching && db.state(sibling) == State::Matching);
    check(db.state(app.command()) == State::Matching);
    db.values[{app.command().key,L""}] = {L"other",false};
    const auto foreign = db.values;
    check(app.change(db,L"md",true) == Result::Conflict && db.values == foreign);
    check(app.change(db,L"md",false) == Result::Conflict && db.values == foreign);
}
#endif

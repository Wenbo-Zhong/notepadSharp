#pragma once
#include <istream>
#include <ostream>

// One document may have a page in each group, but keeps one content/undo owner.
struct TabPlacement {
    bool present = false;
    int group = 0, index = -1, cloneIndex = -1, activeGroup = 0;
    bool selected[2]{};
};
inline bool writeTabPlacement(std::ostream &out,const TabPlacement &p) {
    out << p.present << ' ' << p.group << ' ' << p.index << ' ' << p.cloneIndex << ' '
        << p.activeGroup << ' ' << p.selected[0] << ' ' << p.selected[1];
    return bool(out);
}
inline bool readTabPlacement(std::istream &in,TabPlacement &p) {
    return bool(in >> p.present >> p.group >> p.index >> p.cloneIndex >> p.activeGroup >>
        p.selected[0] >> p.selected[1]) && p.group >= 0 && p.group <= 1 &&
        p.activeGroup >= 0 && p.activeGroup <= 1 && p.index >= -1 && p.cloneIndex >= -1;
}

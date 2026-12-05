// NotepadSharp extension: disk documents may bound variable token allocations.
// Ordinary Scintilla documents retain the upstream allocation behavior.
#ifndef DOCUMENTMEMORY_H
#define DOCUMENTMEMORY_H
namespace Lexilla {
class DocumentMemory {
public:
    virtual ~DocumentMemory() = default;
    virtual void CheckTokenAllocation(Sci_PositionU bytes) const = 0;
};
}
#endif

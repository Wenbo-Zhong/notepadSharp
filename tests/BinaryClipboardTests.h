#pragma once
#include "BinaryClipboard.h"
#include "BinaryEditing.h"
#include "NppCommands.h"

template<class Await>
void runBinaryClipboardTests(const std::filesystem::path &root,wxWindow *parent,const Await &await) {
    struct BinaryHost : TestHost {
        bool readBinaryClipboard(std::string &bytes,uint64_t budget,std::string &error) override {
            return BinaryClipboard::read(bytes,budget,error);
        }
        bool writeBinaryClipboard(const std::string &bytes,std::string &error) override {
            return BinaryClipboard::write(bytes,error);
        }
    } host;
    App app(host); host.observer = &app; app.start();
    const std::string payload = std::string("a\0b\r\nc\r",7)+"中";
    const auto text = [&] { return app.textSnapshot(app.activeDocument()); };
    require(wxTheClipboard->Open(),"seed existing internal binary clipboard");
    auto *internal = new wxDataObjectComposite;
    internal->Add(new wxTextDataObject("a"),true); NativePaste::addBinaryFormat(*internal,payload);
    require(wxTheClipboard->SetData(internal),"publish existing internal NUL format"); wxTheClipboard->Close();
    std::string bytes,error;
    require(BinaryClipboard::read(bytes,1024,error) && bytes == payload,
        "independent binary paste retains existing ordinary-copy private format without NUL truncation");
    host.sci(SCI_ADDTEXT,payload.size(),reinterpret_cast<intptr_t>(payload.data()));
    host.sci(SCI_SETSEL,0,payload.size());
    app.onCommand(CmdCopyBinary);
    require(BinaryClipboard::read(bytes,1024,error) && bytes == payload,
        "binary copy publishes exact NUL, Unicode and EOL bytes without terminator");
    require(wxTheClipboard->Open(),"inspect original binary format");
    wxCustomDataObject length(BinaryClipboard::lengthFormat());
    require(wxTheClipboard->IsSupported(BinaryClipboard::rawFormat()) &&
        wxTheClipboard->GetData(length) && length.GetSize() == 4 &&
        static_cast<const unsigned char *>(length.GetData())[0] == payload.size(),
        "binary clipboard publishes original little-endian 32-bit length");
    wxTheClipboard->Close();
    app.onCommand(CmdCutBinary);
    require(text().empty(),"binary cut removes the original selection");
    app.onCommand(CmdUndo); require(text() == payload,"binary cut has one undo");
    host.sci(SCI_SETSEL,0,payload.size());
    app.onCommand(CmdPasteBinary);
    require(text() == payload,"binary paste keeps EOL bytes in LF editor");
    host.text("target"); host.sci(SCI_EMPTYUNDOBUFFER); host.sci(SCI_SETSEL,1,5);
    app.onCommand(CmdMacroStart); app.onCommand(CmdPasteBinary); app.onCommand(CmdMacroStop);
    require(text() == "t"+payload+"t","ordinary binary command replaces selection using explicit length");
    app.onCommand(CmdUndo); require(text() == "target","ordinary binary paste is one undo");
    host.sci(SCI_SETSEL,1,5); app.onCommand(CmdMacroPlay);
    require(text() == "t"+payload+"t","ordinary macro replays binary command through the window clipboard");
    host.text("target"); host.sci(SCI_SETSEL,1,5); host.sci(SCI_SETREADONLY,1);
    app.onCommand(CmdCutBinary); app.onCommand(CmdPasteBinary);
    require(text() == "target" && BinaryClipboard::read(bytes,1024,error) && bytes == payload,
        "read-only binary edits preserve both document and clipboard");
    host.sci(SCI_SETREADONLY,0);
    require(!BinaryClipboard::read(bytes,2,error) && !error.empty(),"binary paste budget rejects before editing");
    error.clear();
    require(wxTheClipboard->Open(),"seed malformed original binary length");
    auto *data = new wxDataObjectComposite;
    auto *raw = new wxCustomDataObject(BinaryClipboard::rawFormat()); raw->SetData(2,"x"); data->Add(raw,true);
    auto *bad = new wxCustomDataObject(BinaryClipboard::lengthFormat());
    const unsigned char excessive[4] = {255,255,255,127}; bad->SetData(4,excessive); data->Add(bad);
    require(wxTheClipboard->SetData(data),"publish malformed length fixture"); wxTheClipboard->Close();
    host.lastAlert.clear(); app.onCommand(CmdPasteBinary);
    require(!host.lastAlert.empty() && text() == "target" && host.sci(SCI_GETSELECTIONSTART) == 1 &&
        host.sci(SCI_GETSELECTIONEND) == 5,"invalid original clipboard length preserves ordinary text and selection");
    for (const auto &[id,command] : {std::pair<int,Command>{42048,CmdCopyBinary},{42049,CmdCutBinary},{42050,CmdPasteBinary}})
        require(nppCommandId(id) == command,"original binary command maps for macro, shortcut and context menu imports");

    std::string source;
    for (size_t n = 0;n < DiskDocument::PageBytes+100;++n) source += "x\n";
    const auto path = (root/"binary-cross-page.txt").u8string();
    require(writeFileAtomic(path,source,error),"write binary cross-page fixture");
    DiskEditorFrame disk(parent,path,(root/"binary-cross-page-cache").u8string()); disk.Show(); await(disk);
    const auto at = DiskDocument::PageBytes-2;
    disk.setSelection(at,at+6); require(BinaryClipboard::write(payload,error),"seed paged binary paste");
    disk.dispatchCommand(CmdPasteBinary); await(disk);
    const auto expected = source.substr(0,at)+payload+source.substr(at+6);
    const auto diskText = [&] {
        std::string result;
        require(disk.document() != nullptr,"paged binary document remains available");
        for (uint64_t pos = 0;pos < disk.document()->size();) {
            std::string part;
            require(disk.document()->read(pos,static_cast<size_t>(std::min<uint64_t>(
                DiskDocument::PageBytes,disk.document()->size()-pos)),part,error),"read paged binary content in bounded chunks");
            result += part; pos += part.size();
        }
        return result;
    };
    require(diskText() == expected,"binary paste across a page boundary preserves exact bytes");
    disk.dispatchCommand(CmdUndo); await(disk); require(diskText() == source,"cross-page binary paste has one undo");
    disk.setSelection(at,at+6);
    disk.dispatchCommand(CmdMacroStart); disk.dispatchCommand(CmdPasteBinary); await(disk); disk.dispatchCommand(CmdMacroStop);
    require(disk.macroSteps().size() == 1 && disk.macroSteps()[0].kind == 1 &&
        disk.macroSteps()[0].message == CmdPasteBinary,"paged recording stores exactly one semantic binary command");
    disk.dispatchCommand(CmdUndo); await(disk);
    disk.setSelection(at,at+6); require(BinaryClipboard::write(payload,error),"seed current clipboard for paged macro playback");
    disk.playMacro(); await(disk);
    if (diskText() != expected) std::fprintf(stderr,"[binary-macro] actual=%zu expected=%zu status=%s\n",
        diskText().size(),expected.size(),disk.statusText().ToStdString().c_str());
    require(diskText() == expected,"paged macro waits for binary paste publication");
    disk.setSelection(at,at+payload.size()); disk.dispatchCommand(CmdCopyBinary); await(disk);
    require(BinaryClipboard::read(bytes,1024,error) && bytes == payload,"paged binary copy preserves embedded NUL");
    disk.dispatchCommand(CmdCutBinary); await(disk);
    require(diskText() == source.substr(0,at)+source.substr(at+6),"paged binary cut applies a prepared snapshot");
    disk.dispatchCommand(CmdUndo); await(disk); require(diskText() == expected,"paged binary cut has one undo");
    disk.setUserReadOnly(true); disk.dispatchCommand(CmdCutBinary); await(disk);
    require(diskText() == expected,"read-only paged binary cut is unchanged");
    disk.setUserReadOnly(false);
    // Exercise an entire selection larger than a page, including the inserted NUL.
    disk.setSelection(0,expected.size()); disk.dispatchCommand(CmdCopyBinary); await(disk);
    require(BinaryClipboard::read(bytes,expected.size(),error) && bytes == expected,"full paged binary copy is not truncated to visible page");
    const std::string rawBytes("\xff\0\x80\xe2",4);
    std::string converted;
    require(!TextEncoding::decodeAs(rawBytes,"UTF-8",converted,error) &&
        !TextEncoding::encode(rawBytes,"UTF-8",converted,error) &&
        !TextEncoding::encode(rawBytes,"UTF-16 LE",converted,error),
        "binary support retains strict validation for Unicode decoding and other encodings");
    require(TextEncoding::encodeEditorText(rawBytes,"UTF-8",converted,error) && converted == rawBytes &&
        !TextEncoding::encodeEditorText(rawBytes,"UTF-16 LE",converted,error),
        "editor serialization preserves raw UTF-8 bytes while other encodings remain strict");
    require(BinaryClipboard::write(rawBytes,error),"publish non-UTF-8 binary bytes");
    host.text("target"); host.sci(SCI_SETSEL,0,6); app.onCommand(CmdPasteBinary);
    require(text() == rawBytes,"ordinary binary paste preserves invalid and incomplete UTF-8 bytes");
    host.savePath = (root/"ordinary-raw-session.nss").u8string(); app.onCommand(CmdSaveSession);
    host.text("changed"); host.openPath = host.savePath; app.onCommand(CmdLoadSession);
    require(text() == rawBytes,"portable ordinary session restores arbitrary editor bytes");
    host.savePath = (root/"ordinary-raw-saved.txt").u8string(); app.onCommand(CmdSave);
    std::ifstream ordinarySaved(std::filesystem::u8path(host.savePath),std::ios::binary);
    require(std::string((std::istreambuf_iterator<char>(ordinarySaved)),{}) == rawBytes &&
        !app.documents().back().modified,"ordinary UTF-8 save preserves arbitrary clipboard bytes");
    disk.setSelection(at,at+payload.size()); disk.dispatchCommand(CmdPasteBinary); await(disk);
    const auto rawExpected = source.substr(0,at)+rawBytes+source.substr(at+6);
    if (diskText() != rawExpected || disk.editor()->send(SCI_GETREADONLY))
        std::fprintf(stderr,"[binary-raw] size=%zu expected=%zu readonly=%lld encoding=%s status=%s\n",
            diskText().size(),rawExpected.size(),static_cast<long long>(disk.editor()->send(SCI_GETREADONLY)),
            disk.document()->encoding().c_str(),disk.statusText().ToStdString().c_str());
    require(diskText() == rawExpected && !disk.editor()->send(SCI_GETREADONLY),
        "paged binary paste preserves non-UTF-8 bytes and keeps the text view usable");
    disk.setSelection(at,at+rawBytes.size()); disk.dispatchCommand(CmdCopyBinary); await(disk);
    require(BinaryClipboard::read(bytes,1024,error) && bytes == rawBytes,"paged copy preserves arbitrary binary bytes after paste");
    disk.dispatchCommand(CmdCutBinary); await(disk);
    require(diskText() == source.substr(0,at)+source.substr(at+6),"paged arbitrary-byte binary cut remains usable");
    disk.dispatchCommand(CmdUndo); await(disk); require(diskText() == rawExpected,"arbitrary-byte binary cut has one undo");
    disk.setSelection(disk.document()->size(),disk.document()->size());
    disk.dispatchCommand(CmdPasteBinary); await(disk);
    require(diskText() == rawExpected+rawBytes && !disk.editor()->send(SCI_GETREADONLY),
        "incomplete UTF-8 bytes at EOF remain editable after binary paste");
    DiskDocument::Progress progress;
    const auto snapshot = StreamArtifacts::PrintSnapshot::create(*disk.document(),false,progress,error);
    require(snapshot && snapshot->window(at,rawBytes.size(),bytes,error) && bytes == rawBytes,
        "layout snapshot windows preserve invalid UTF-8 at chunk boundaries");
    uint64_t mapped = 0;
    require(snapshot->sourcePosition(at+3,mapped,progress,error) && mapped == at+3 &&
        snapshot->utf8Position(at+3,mapped,progress,error) && mapped == at+3,
        "layout snapshots map arbitrary-byte positions without Unicode expansion");
    disk.dispatchCommand(CmdSave); await(disk);
    std::ifstream saved(std::filesystem::u8path(path),std::ios::binary);
    const std::string savedBytes((std::istreambuf_iterator<char>(saved)),{});
    require(!disk.document()->modified() && savedBytes == rawExpected+rawBytes,
        "paged UTF-8 save preserves arbitrary clipboard bytes exactly");
}

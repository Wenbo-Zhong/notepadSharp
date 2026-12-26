#include "App.h"
#include "GlobalStyleOverride.h"
#include "FileReadOnly.h"
#include "ViewPreferences.h"
#include "NativeLanguages.h"
#include "Navigator.h"
#include "FolderSearch.h"
#include "TextEncoding.h"
#include "DocumentTools.h"
#include "DiskDocument.h"
#include "AtomicFile.h"
#include "NppPreferences.h"
#include "AutomaticIndent.h"
#include "BinaryEditing.h"
#include "TabColours.h"
#include "IndentCommands.h"
#include "SearchPreferences.h"
#include "LineEnding.h"
#include "ConfigurationPublication.h"
#include "DocumentTitle.h"
#include "DelimiterSelection.h"
#include "EditorTextCursor.h"
#include "DocumentNames.h"

#include "ILexer.h"
#include "Lexilla.h"
#include "Scintilla.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <set>

static bool hasLongLines(size_t bytes,intptr_t lines) {
    return bytes >= 256*1024 && bytes/static_cast<size_t>(std::max<intptr_t>(1,lines)) >= 64*1024;
}

void Host::updateLineNumberMargins(int doc,bool shown,bool dynamic) {
    updateLineNumberMargin([&](unsigned m,uintptr_t w,intptr_t l) { return send(doc,m,w,l); },shown,dynamic);
}
void Host::initializeEditorZoom(int doc,const EditorSettings &settings) {
    send(doc,SCI_SETZOOM,settings.zoom,0);
}

namespace {

extern "C" Scintilla::ILexer5 *LEXILLA_CALL CreateLexer(const char *name);

std::string fileNameOf(const std::string &path) {
    return std::filesystem::u8path(path).filename().u8string();
}

std::string readFile(const std::string &path, std::string &error,uint64_t limit = DiskDocument::NormalLimit) {
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in) {
        error = "无法打开文件。";
        return {};
    }
    std::string bytes;
    char buffer[65536];
    while (in) {
        in.read(buffer,sizeof(buffer));
        const auto n = static_cast<size_t>(in.gcount());
        if (bytes.size()+n > limit) {
            error = "文件超过 "+std::to_string(limit/(1024*1024))+" MiB，请使用分页编辑窗口。";
            return {};
        }
        bytes.append(buffer,n);
    }
    if (in.bad()) { error = "读取文件失败。"; return {}; }
    return bytes;
}

struct Lang {
    const char *lexer;
};

Lang languageFor(const std::string &path) {
    std::string ext = std::filesystem::u8path(path).extension().u8string();
    auto name = fileNameOf(path);
    for (char &ch : name) if (ch >= 'A' && ch <= 'Z') ch += 'a'-'A';
    const std::pair<const char *,const char *> namedLanguages[] = {
        {"makefile","makefile"},{"gnumakefile","makefile"},{"cmakelists.txt","cmake"},
        {"sconstruct","python"},{"sconscript","python"},{"wscript","python"},
        {"rakefile","ruby"},{"vagrantfile","ruby"},{"crontab","bash"},{"pkgbuild","bash"},{"apkbuild","bash"}};
    for (const auto &[file,lexer] : namedLanguages) if (name == file) return {lexer};
    for (char &ch : ext) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    // Vocabulary is supplied once, by lexerKeywordDefaults using language identity.
    if (ext == ".c" || ext == ".lex" || ext == ".java" || ext == ".cs") return {"cpp"};
    if (ext == ".h" || ext == ".cc" || ext == ".cpp" || ext == ".cxx" || ext == ".c++" ||
        ext == ".hpp" || ext == ".hh" || ext == ".hxx" || ext == ".ino") {
        return {"cpp"};
    }
    if (ext == ".js" || ext == ".jsx" || ext == ".ts" || ext == ".tsx") {
        return {"cpp"};
    }
    if (ext == ".py") {
        return {"python"};
    }
    if (ext == ".rs") {
        return {"rust"};
    }
    if (ext == ".json") return {"json"};
    if (ext == ".xml" || ext == ".svg") return {"xml"};
    if (ext == ".html" || ext == ".htm") return {"hypertext"};
    if (ext == ".css") return {"css"};
    if (ext == ".md" || ext == ".markdown") return {"markdown"};
    if (ext == ".sh" || ext == ".bash") return {"bash"};
    if (ext == ".lua") return {"lua"};
    if (ext == ".sql") return {"sql"};
    if (ext == ".yml" || ext == ".yaml") return {"yaml"};
    if (ext == ".cmake") return {"cmake"};
    if (ext == ".mak") return {"makefile"};
    if (ext == ".rb") return {"ruby"};
    if (ext == ".pl" || ext == ".pm") return {"perl"};
    if (ext == ".php") return {"hypertext"};
    // Explicit entries and common aliases share the same lexer as the language menu.
    const std::pair<const char *,const char *> aliases[] = {
        {".go","go"},{".kt","kotlin"},{".kts","kotlin"},{".swift","swift"},
        {".c++","cpp"},{".hxx","cpp"},{".mjs","cpp"},{".cjs","cpp"},
        {".s","asm"},{".cmd","batch"},{".ads","ada"},{".adb","ada"},
        {".mli","caml"},{".ex","erlang"},{".exs","erlang"},{".hrl","erlang"},
        {".f95","fortran"},{".f03","fortran"},{".f08","fortran"},
        {".properties","props"},{".cfg","props"},{".lsp","lisp"},{".clj","lisp"},
        {".cljc","lisp"},{".cljs","lisp"},{".rkt","lisp"},{".scm","lisp"},
        {".psm1","powershell"},{".psd1","powershell"},{".p6","raku"},{".sv","verilog"},
        {".svh","verilog"},{".vh","verilog"},{".vhdl","vhdl"},{".patch","diff"},
        {".asciidoc","asciidoc"},{".pot","po"},{".eps","ps"},{".fsh","fsharp"},
        {".fsx","fsharp"},{".rst","null"},{".sttxt","fcST"}};
    for (const auto &[suffix,name] : aliases) if (ext == suffix) return {name};
    if (!ext.empty()) for (const auto &choice : languageChoices)
        if (*choice.lexer && ext == std::filesystem::u8path(choice.example).extension().u8string())
            return {choice.lexer};
    return {"null"};
}

}  // namespace

App::App(Host &host) : host_(host) {}

std::string App::lexerForPath(const std::string &path) { return languageFor(path).lexer; }
bool App::executeEditorMacro(const MacroStep &step,
    const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &dispatch,
    const std::string &path,const EditorSettings &settings,std::string &error,const SyntaxConfiguration *syntax) {
    error.clear();
    if ((step.kind != 1 && step.kind != 3) || !validateMacroSteps({step})) {
        error = "不是有效的编辑/列插入宏动作。"; return false;
    }
    class BorrowedHost final : public Host {
        const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &dispatch_;
        std::string &error_;
    public:
        BorrowedHost(const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &d,std::string &e) : dispatch_(d),error_(e) {}
        intptr_t send(int,unsigned m,uintptr_t w,intptr_t l) override { return dispatch_(m,w,l); }
        int createEditor() override { return 0; }
        void destroyEditor(int) override {}
        void showEditor(int) override {}
        void setWindowTitle(const std::string &) override {}
        void setStatus(const std::string &) override {}
        void setTabTitle(int,const std::string &) override {}
        std::string promptOpenPath() override { return {}; }
        std::string promptSavePath(const std::string &) override { return {}; }
        SaveChoice askSave(const std::string &) override { return SaveChoice::Cancel; }
        void alert(const std::string &message) override { error_ = message; }
        bool clipboardFormat(const std::string &,std::string &) override {
            error_ = "剪贴板源码操作需要由窗口提供剪贴板格式。"; return false;
        }
        void copyAllDocumentNames(bool) override { error_ = "复制全部文件列表需要由主窗口执行。"; }
        FindRequest promptFind(const FindRequest &,bool) override { return {}; }
        int promptGoto(int,int) override { return 0; }
        std::string monoFont() const override { return "Courier"; }
        int defaultEol() const override { return SC_EOL_LF; }
        void quit() override {}
    } host(dispatch,error);
    App executor(host); executor.settings_ = settings;
    Doc doc; doc.id = 1; doc.path = path; doc.lexer = languageFor(path).lexer;
    if (syntax) {
        doc.lexer = syntax->lexer;
        if (syntax->custom) {
            executor.customLanguages_.push_back(*syntax->custom);
            doc.customLanguage = syntax->custom->name;
        } else {
            doc.language = languageChoiceForIdentity(syntaxThemeLanguage(syntax->properties,syntax->lexer));
            if (doc.language < 0) for (int n = 0;n < languageChoiceCount;++n) if (doc.lexer == languageChoices[n].lexer) {
                doc.language = n; break;
            }
        }
    }
    executor.docs_.push_back(std::move(doc)); executor.active_ = 0;
    if (step.kind == 3) executor.insertColumn(step.column);
    else executor.onCommand(static_cast<Command>(step.message));
    return error.empty();
}

std::vector<DocumentInfo> App::documents() const {
    std::vector<DocumentInfo> result;
    for (const auto &doc : docs_) {
        std::string custom;
        if (doc.lexer == "notepadsharp_custom") {
            if (doc.customLanguage == customLanguageTemplateKey) custom = customLanguageTemplate_.name;
            else if (const auto *value = customLanguageFor(customLanguages_,documentIdentity(doc),doc.customLanguage))
                custom = value->name;
        }
        const auto language = doc.navigationLanguage.empty() ?
            navigationLanguage(doc.language >= 0 ? languageChoices[doc.language].example : documentIdentity(doc),doc.lexer,custom) : doc.navigationLanguage;
        result.push_back({doc.id, displayName(doc), doc.path, language, doc.modified,doc.pinned,doc.tabColor});
    }
    return result;
}
int App::activeDocument() const {
    return active_ >= 0 && active_ < static_cast<int>(docs_.size()) ? docs_[active_].id : 0;
}
std::string App::activeText() { return active() ? documentText(active()->id) : std::string(); }
intptr_t App::documentLength(int doc) { return findDoc(doc) ? sendTo(doc,SCI_GETLENGTH) : -1; }
std::string App::activeSelection(uint64_t maxBytes) {
    if (!active()) return {};
    const auto begin = send(SCI_GETSELECTIONSTART), end = send(SCI_GETSELECTIONEND);
    if (!maxBytes) maxBytes = ResourceLimits::mib(settings_.resources.toolInputMiB);
    if (end-begin > static_cast<int64_t>(maxBytes)) return {};
    std::string result(static_cast<size_t>(end-begin)+1,'\0');
    send(SCI_SETTARGETRANGE,begin,end);
    send(SCI_GETTARGETTEXT,0,reinterpret_cast<intptr_t>(result.data()));
    result.resize(static_cast<size_t>(end-begin)); return result;
}
ToolContext App::toolContext(const std::string &workspace) {
    ToolContext context;
    if (auto *doc = active()) {
        context.file = doc->path;
        context.bufferName = bufferName(*doc);
        context.selectionTooLarge = send(SCI_GETSELECTIONEND)-send(SCI_GETSELECTIONSTART) >
            static_cast<int64_t>(ResourceLimits::mib(settings_.resources.toolInputMiB));
        context.selectionUnsupported = send(SCI_GETSELECTIONS) != 1 || send(SCI_SELECTIONISRECTANGLE);
        context.selection = activeSelection();
        const auto caret = send(SCI_GETCURRENTPOS);
        context.line = static_cast<size_t>(send(SCI_LINEFROMPOSITION,caret)+1);
        context.lineCaretBytes = static_cast<size_t>(caret-send(SCI_POSITIONFROMLINE,context.line-1));
        context.column = static_cast<size_t>(send(SCI_GETCOLUMN,caret)+1);
        const auto maximum = ResourceLimits::mib(settings_.resources.toolInputMiB);
        const auto read = [&](int64_t begin,int64_t end,std::string &text,bool &tooLarge) {
            tooLarge = end-begin > static_cast<int64_t>(maximum);
            if (tooLarge) return;
            text.resize(static_cast<size_t>(end-begin)+1);
            Sci_TextRangeFull range{{begin,end},text.data()};
            send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); text.pop_back();
        };
        auto lineEnd = send(SCI_POSITIONFROMLINE,context.line);
        if (lineEnd < 0) lineEnd = send(SCI_GETLENGTH);
        read(send(SCI_POSITIONFROMLINE,context.line-1),lineEnd,context.lineText,context.lineTooLarge);
        read(send(SCI_WORDSTARTPOSITION,caret,1),send(SCI_WORDENDPOSITION,caret,1),context.word,context.wordTooLarge);
    }
    context.workspace = workspace; return context;
}
bool App::documentToolCommand(Command command) {
    using Operation = DocumentTools::Operation;
    Operation operation;
    switch (command) {
    case CmdFormatJson: operation = Operation::Json; break;
    case CmdFormatXml: operation = Operation::Xml; break;
    case CmdBase64Encode: operation = Operation::Base64Encode; break;
    case CmdBase64Decode: operation = Operation::Base64Decode; break;
    case CmdUrlEncode: operation = Operation::UrlEncode; break;
    case CmdUrlDecode: operation = Operation::UrlDecode; break;
    case CmdSha256: case CmdCopySha256Hash: operation = Operation::Sha256; break;
    case CmdFormatJavascript: operation = Operation::Javascript; break;
    case CmdMd5: case CmdCopyMd5Hash: operation = Operation::Md5; break;
    case CmdSha1: case CmdCopySha1Hash: operation = Operation::Sha1; break;
    case CmdSha512: case CmdCopySha512Hash: operation = Operation::Sha512; break;
    case CmdSha3: operation = Operation::Sha3; break;
    case CmdCrc32: operation = Operation::Crc32; break;
    default: return false;
    }
    if (!active()) return true;
    const bool hash = operation == Operation::Sha256 || operation == Operation::Md5 ||
        operation == Operation::Sha1 || operation == Operation::Sha3 || operation == Operation::Crc32 ||
        operation == Operation::Sha512;
    const bool originalHash = command >= CmdCopyMd5Hash && command <= CmdCopySha512Hash;
    if (originalHash && (send(SCI_GETSELECTIONS) != 1 || send(SCI_GETSELECTIONSTART) == send(SCI_GETSELECTIONEND)))
        return true;
    if (!hash && (active()->transient || send(SCI_GETREADONLY))) { host_.alert("当前文档为只读。"); return true; }
    if (send(SCI_GETSELECTIONS) != 1 || (!originalHash && send(SCI_SELECTIONISRECTANGLE))) { host_.alert("文本转换需要一个普通选区。"); return true; }
    auto begin = send(SCI_GETSELECTIONSTART), end = send(SCI_GETSELECTIONEND);
    const bool selected = begin != end;
    if (!selected) { begin = 0; end = send(SCI_GETLENGTH); }
    if (end-begin > static_cast<int64_t>(ResourceLimits::mib(settings_.resources.toolInputMiB))) {
        host_.alert("文本转换输入超过资源限额。"); return true;
    }
    const auto length = originalHash ? send(SCI_GETSELTEXT)+1 : end-begin+1;
    if (length > static_cast<int64_t>(ResourceLimits::mib(settings_.resources.toolInputMiB))+1) {
        host_.alert("文本转换输入超过资源限额。"); return true;
    }
    std::string input(static_cast<size_t>(std::max<intptr_t>(length,1)),'\0'), output,error;
    if (originalHash) send(SCI_GETSELTEXT,0,reinterpret_cast<intptr_t>(input.data()));
    else {
        send(SCI_SETTARGETRANGE,begin,end); send(SCI_GETTARGETTEXT,0,reinterpret_cast<intptr_t>(input.data()));
        input.resize(static_cast<size_t>(end-begin));
    }
    if (originalHash) {
        const auto zero = input.find('\0');
        if (zero != std::string::npos) input.resize(zero);
    }
    if (!DocumentTools::transform(operation,input,static_cast<int>(send(SCI_GETTABWIDTH)),output,error,settings_.resources)) { host_.alert(error); return true; }
    if (hash) {
        send(SCI_COPYTEXT,output.size(),reinterpret_cast<intptr_t>(output.data()));
        if (originalHash) return true;
        const std::string name = operation == Operation::Md5 ? "MD5" : operation == Operation::Sha1 ? "SHA-1" :
            operation == Operation::Sha512 ? "SHA-512" :
            operation == Operation::Sha3 ? "SHA3-256" : operation == Operation::Crc32 ? "CRC32" : "SHA-256";
        host_.alert(name+"（UTF-8 文本字节）\n" + output + "\n已复制到剪贴板。"); return true;
    }
    if (operation == Operation::Json || operation == Operation::Xml || operation == Operation::Javascript) {
        const auto mode = send(SCI_GETEOLMODE);
        if (mode != SC_EOL_LF) {
            std::string adjusted;
            for (char c : output) { if (c == '\n') adjusted += mode == SC_EOL_CRLF ? "\r\n" : "\r"; else adjusted += c; }
            output = std::move(adjusted);
        }
    }
    if (output != input) {
        send(SCI_BEGINUNDOACTION); send(SCI_SETTARGETRANGE,begin,end);
        send(SCI_REPLACETARGET,output.size(),reinterpret_cast<intptr_t>(output.data())); send(SCI_ENDUNDOACTION);
        if (selected) send(SCI_SETSEL,begin,begin+static_cast<intptr_t>(output.size()));
    }
    return true;
}
void App::gotoPosition(size_t position) {
    const auto target = std::min<size_t>(position,static_cast<size_t>(send(SCI_GETLENGTH)));
    // A new document and the default command-line 1:1 both land here. Do
    // not measure an entire line just to scroll to an already visible origin.
    if (target == 0 && !send(SCI_GETFIRSTVISIBLELINE) && !send(SCI_GETXOFFSET) &&
        send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_DISABLED)
        send(SCI_SETEMPTYSELECTION,0);
    else
        send(SCI_GOTOPOS,target); // Also calls EnsureCaretVisible.
}
void App::gotoLine(uint64_t line,uint64_t column) {
    if (!active() || !line || !column) return;
    const auto count = static_cast<uint64_t>(send(SCI_GETLINECOUNT));
    const auto target = static_cast<intptr_t>(std::min(line,count)-1);
    const auto position = send(SCI_FINDCOLUMN,target,static_cast<intptr_t>(std::min<uint64_t>(column-1,INT32_MAX)));
    send(SCI_ENSUREVISIBLE,target);
    gotoPosition(position);
    updateStatus();
}
bool App::setTabColor(int color) {
    auto *doc = active();
    if (!doc || !TabColours::valid(color)) return false;
    doc->tabColor = color; touchTitles(); checkpoint(); return true;
}
bool App::renameActiveTab(const std::string &name) {
    auto *doc = active();
    if (!doc || !doc->path.empty() || doc->transient) return false;
    if (name == doc->bufferName) return true;
    std::string trimmed;
    if (!validateTabName(name,trimmed)) return false;
    doc->bufferName = trimmed; doc->tabRenamed = true;
    if (!doc->languageFromMenu) { doc->language = -1; doc->customLanguage.clear(); }
    doc->navigationLanguage.clear();
    applyLexer(*doc); applyView(doc->id); touchTitles(); checkpoint(); return true;
}
bool App::validateTabName(const std::string &name,std::string &trimmed) {
    trimmed = trimDocumentName(name);
    if (trimmed.empty()) {
        host_.alertMessage(nativeMessage(settings_,"RenameTabTemporaryNameIsEmpty","重命名失败",
            "指定的名称不能为空，也不能只包含空格或制表符。")); return false;
    }
    if (!validDocumentName(trimmed)) {
        host_.alert("标签名称最多 63 个字符，不能含文件名保留字符。"); return false;
    }
    const auto key = documentNameKey(trimmed);
    for (const auto &other : docs_) if (documentNameKey(documentIdentity(other)) == key) {
        host_.alertMessage(nativeMessage(settings_,"RenameTabTemporaryNameAlreadyInUse","重命名失败",
            "此名称已在其他标签页使用。")); return false;
    }
    for (const auto &other : host_.specialDocuments())
        if (documentNameKey(other.path.empty() ? other.name : other.path) == key) {
            host_.alertMessage(nativeMessage(settings_,"RenameTabTemporaryNameAlreadyInUse","重命名失败",
                "此名称已在其他标签页使用。")); return false;
        }
    return true;
}

bool App::renameActiveFile(const std::string &path) {
    auto *doc = active();
    if (!doc || doc->path.empty() || doc->transient || doc->monitoring || path.empty()) return false;
    if (doc->diskChanged || diskChanged(*doc) || diskContentChanged(*doc)) { host_.alert("源文件已变化，请先重新载入。"); return false; }
    std::error_code ec;
    const auto old = doc->path;
    const auto oldKey = std::filesystem::absolute(std::filesystem::u8path(old),ec).lexically_normal().u8string();
    if (ec) { host_.alert("源路径无效。"); return false; }
    const auto target = std::filesystem::absolute(std::filesystem::u8path(path),ec).lexically_normal().u8string();
    if (ec) { host_.alert("目标路径无效。"); return false; }
    if (std::filesystem::equivalent(std::filesystem::u8path(old),std::filesystem::u8path(target),ec) && !ec) return true;
    for (const auto &other : docs_) if (other.id != doc->id && other.path == target) { host_.alert("目标已在另一个标签打开。"); return false; }
    std::string error;
    const auto previous = readFile(old,error,fullTextLimit);
    if (!error.empty() || !renameFileChecked(old,target,previous,error)) { host_.alert(error); return false; }
    recentFiles_.erase(std::remove(recentFiles_.begin(),recentFiles_.end(),oldKey),recentFiles_.end());
    closedFiles_.erase(std::remove(closedFiles_.begin(),closedFiles_.end(),old),closedFiles_.end());
    doc->path = target; doc->recoveryKey.clear(); observeDisk(*doc); rememberFile(target);
    if (!doc->languageFromMenu) { doc->language = -1; doc->customLanguage.clear(); }
    applyLexer(*doc); applyView(doc->id); touchTitles(); checkpoint(); return true;
}
bool App::deleteActiveFile() {
    auto *doc = active();
    if (!doc || doc->path.empty() || doc->transient || doc->monitoring) return false;
    if (doc->diskChanged || diskChanged(*doc) || diskContentChanged(*doc)) { host_.alert("文件已变化，请先重新载入。"); return false; }
    const auto path = doc->path;
    std::error_code ec;
    const auto key = std::filesystem::absolute(std::filesystem::u8path(path),ec).lexically_normal().u8string();
    if (ec) { host_.alert("文件路径无效。"); return false; }
    std::string error;
    const auto previous = readFile(path,error,fullTextLimit);
    if (!error.empty()) { host_.alert(error); return false; }
    if (!host_.askDeleteFile(path)) return false;
    if (!trashFileChecked(path,previous,error)) {
        auto message = nativeMessage(settings_,"DeleteFileFailed","文件删除失败","无法将文件移入回收站。");
        if (!error.empty()) message.body += "\n"+error;
        host_.alertMessage(message); return false;
    }
    recentFiles_.erase(std::remove(recentFiles_.begin(),recentFiles_.end(),key),recentFiles_.end());
    closedFiles_.erase(std::remove(closedFiles_.begin(),closedFiles_.end(),path),closedFiles_.end());
    const int id = doc->id;
    doc->path.clear(); doc->modified = false;
    closeUnchangedDocument(id);
    return true;
}

EditorSettings App::settings() const {
    auto s = settings_;
    s.fontSize = fontSize_; s.fontWeight = fontWeight_; s.italic = fontItalic_;
    s.zoom = zoom_; s.wrap = wrap_; s.lineNumbers = lineNumbers_;
    s.whitespace = whitespace_; s.eolVisible = eolVisible_; s.autoComplete = autoComplete_;
    host_.captureViewPreferences(s);
    return s;
}
bool App::recordUpdateDate(int date) {
    if (!canWriteState() || suppressSettingsSave_ || !settings_.updateMode) return false;
    auto updated = settings();
    updated.nextUpdateDate = date;
    if (!saveSettings((std::filesystem::u8path(host_.stateDirectory())/"settings.nsp").u8string(),updated))
        return false;
    settings_.nextUpdateDate = date;
    return true;
}

bool App::setSettings(const EditorSettings &s) {
    if (!validateSettings(s) || !validateCustomLanguages(customLanguages_,s.resources)) return false;
    if (completionJob_) completionJob_->progress.cancel = true;
    completionCapture_.reset(); pendingCompletion_ = false;
    settings_ = s;
    if (recentFiles_.size() > size_t(s.recentFileCount)) recentFiles_.resize(s.recentFileCount);
    fontSize_ = s.fontSize; fontWeight_ = s.fontWeight; fontItalic_ = s.italic;
    zoom_ = s.zoom; wrap_ = s.wrap; lineNumbers_ = s.lineNumbers;
    whitespace_ = s.whitespace; eolVisible_ = s.eolVisible; autoComplete_ = s.autoComplete;
    refreshView();
    for (auto &doc : docs_) { doc.decorationRevision = SIZE_MAX; applyLexer(doc); }
    host_.settingsChanged(s);
    if (stateLock_ != -1 && !suppressSettingsSave_) {
        const auto path = (std::filesystem::u8path(host_.stateDirectory()) / "settings.nsp").u8string();
        if (!saveSettings(path, settings())) host_.alert("设置写入失败。");
    }
    touchTitles();
    return true;
}
bool App::saveSettingsChecked(const EditorSettings &candidate,std::string &error) {
    if (stateLock_ == -1 || suppressSettingsSave_) {
        error = "当前实例不能保存设置。"; return false;
    }
    if (!validateSettings(candidate) || !validateCustomLanguages(customLanguages_,candidate.resources)) {
        error = "设置无效或自定义语言超过资源预算。"; return false;
    }
    std::string bytes;
    if (!serializeSettings(candidate,bytes)) { error = "无法序列化设置。"; return false; }
    ConfigurationPublication publication;
    const auto path = (std::filesystem::u8path(host_.stateDirectory())/"settings.nsp").u8string();
    const auto budget = ResourceLimits::mib(std::max(candidate.resources.sessionMetadataMiB,
        settings_.resources.sessionMetadataMiB)+std::max(candidate.resources.themeMiB,settings_.resources.themeMiB))*2+2*1024*1024;
    if (!publication.prepare(path,bytes,budget,error) || !publication.publish(error)) return false;
    suppressSettingsSave_ = true;
    const bool applied = setSettings(candidate);
    suppressSettingsSave_ = false;
    if (!applied) {
        error = "设置未应用。"; std::string failure;
        if (!publication.rollback(failure)) error += "\n设置回滚失败："+failure;
    }
    return applied;
}
bool App::rememberColumnEditor(const ColumnEditorSettings &column) {
    auto candidate = settings_; candidate.columnEditor = column;
    if (!validateSettings(candidate)) return false;
    settings_.columnEditor = column;
    if (stateLock_ != -1 && !suppressSettingsSave_) {
        const auto path = (std::filesystem::u8path(host_.stateDirectory())/"settings.nsp").u8string();
        if (!saveSettings(path,settings())) { host_.alert("列编辑设置写入失败。"); return false; }
    }
    return true;
}
void App::setGlobalReadOnly(bool enabled,bool forbidden) {
    globalReadOnly_ = enabled || forbidden; savingForbidden_ = forbidden;
    if (globalReadOnly_) for (auto &doc : docs_) if (!doc.transient) setUserReadOnly(doc.id,true);
    updateStatus();
}
void App::refreshDecorations(const DecorationSend &origin,int docId) {
    if (decorating_ || !origin) return;
    decorating_ = true;
    struct Reset { bool &flag; ~Reset() { flag = false; } } reset{decorating_};
    const auto word = smartSelection(origin,settings_,find_.wholeWord);
    auto views = host_.decorationViews(docId);
    if (views.empty()) views.push_back({docId,origin});
    const int sourceId = docId ? docId : views.front().document;
    std::set<intptr_t> cleared;
    for (size_t n = 0;n < views.size();++n) {
        const auto &view = views[n];
        if (!view.send) continue;
        // applyPortableViewPreferences sets indicator styles for both panes.
        // Reapplying them on every UI update invalidates the entire line layout.
        const bool first = cleared.insert(view.send(SCI_GETDOCPOINTER,0,0)).second;
        if (first) { clearDecoration(view.send,SmartIndicator); clearDecoration(view.send,UrlIndicator); }
        if (settings_.smartOtherView || (n == 0 && view.document == sourceId))
            highlightVisibleWord(view.send,word,settings_.smartUseFind ? find_.matchCase : settings_.smartMatchCase,
                settings_.smartUseFind ? find_.wholeWord : settings_.smartWholeWord);
        highlightVisibleUrls(view.send,settings_,false);
    }
    auto *doc = findDoc(docId);
    if (!doc) return;
    if (!settings_.tagHighlight || !markupLanguage(doc->syntaxLanguage)) {
        renderMarkup(origin,{},false); return;
    }
    const auto caret = origin(SCI_GETCURRENTPOS,0,0);
    if (doc->decorationRevision != doc->revision || doc->decorationCaret != caret) {
        DiskDocument::Progress progress; std::string error;
        const auto size = uint64_t(origin(SCI_GETLENGTH,0,0));
        const TextEncoding::ByteReader read = [&](uint64_t start,size_t count,std::string &text,std::string &) {
            text.assign(count+1,0); Sci_TextRangeFull range{{intptr_t(start),intptr_t(start+count)},text.data()};
            origin(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); text.resize(count); return true;
        };
        if (!matchMarkup(read,size,caret,doc->syntaxLanguage == "xml" ||
            std::filesystem::u8path(doc->path).extension() == ".xhtml",settings_.tagNonHtml,
            doc->markup,progress,error,settings_.resources)) {
            doc->markup = {}; host_.setStatus(error);
        }
        doc->decorationRevision = doc->revision; doc->decorationCaret = caret;
    }
    renderMarkup(origin,doc->markup,settings_.tagAttributes);
}

App::Doc *App::active() {
    if (active_ < 0 || active_ >= static_cast<int>(docs_.size())) {
        return nullptr;
    }
    return &docs_[static_cast<size_t>(active_)];
}

App::Doc *App::findDoc(int id) {
    return const_cast<Doc *>(static_cast<const App &>(*this).findDoc(id));
}
const App::Doc *App::findDoc(int id) const {
    for (const Doc &doc : docs_) {
        if (doc.id == id) {
            return &doc;
        }
    }
    return nullptr;
}

intptr_t App::sendTo(int doc, unsigned msg, uintptr_t w, intptr_t l) {
    return host_.send(doc, msg, w, l);
}

intptr_t App::send(unsigned msg, uintptr_t w, intptr_t l) {
    Doc *doc = active();
    if (!doc) {
        return 0;
    }
    return sendTo(doc->id, msg, w, l);
}

std::string App::bufferName(const Doc &doc) const {
    return doc.transient ? "搜索结果" : doc.path.empty() ? doc.bufferName : fileNameOf(doc.path);
}
std::string App::documentIdentity(const Doc &doc) const {
    return doc.path.empty() ? doc.bufferName : doc.path;
}
std::string App::nextUntitledName() const {
    const auto prefix = nativeMiscString(settings_,"tab-untitled-string","new ");
    std::set<size_t> used;
    for (const auto &doc : docs_) if (doc.path.empty() && !doc.transient)
        used.insert(untitledDocumentNumber(doc.bufferName,prefix));
    for (const auto &doc : host_.specialDocuments()) if (doc.path.empty())
        used.insert(untitledDocumentNumber(doc.name,prefix));
    size_t number = 1;
    while (used.count(number)) ++number;
    return prefix+std::to_string(number);
}
std::string App::displayName(const Doc &doc) const {
    std::string name = bufferName(doc);
    if (doc.pinned) name = "[固定] "+name;
    if (doc.modified) {
        name += "*";
    }
    return name;
}

void App::applyTheme(int doc) {
    const auto *document = findDoc(doc);
    const auto configuration = syntaxForPath(document ? documentIdentity(*document) : "",
        document ? document->language : -1,document ? document->customLanguage : "");
    themeSyntaxEditor([&](unsigned msg,uintptr_t w,intptr_t l) { return sendTo(doc,msg,w,l); },configuration);
}

void App::themeSyntaxEditor(const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &send,
    const SyntaxConfiguration &configuration) const {
    auto s = [&](unsigned msg,uintptr_t w = 0,intptr_t l = 0) { return send(msg,w,l); };
    const std::string font = settings_.fontFace.empty() ? host_.monoFont() : settings_.fontFace;
    const int foreground = 0x202020;
    const int background = 0xFFFFFF;
    const auto language = syntaxThemeLanguage(configuration.properties,configuration.lexer);
    const bool nfo = language == "nfo";
    s(SCI_STYLERESETDEFAULT);
    s(SCI_STYLESETFONT, STYLE_DEFAULT, reinterpret_cast<intptr_t>(font.c_str()));
    s(SCI_STYLESETSIZE, STYLE_DEFAULT, fontSize_);
    s(SCI_STYLESETWEIGHT, STYLE_DEFAULT, fontWeight_);
    s(SCI_STYLESETITALIC, STYLE_DEFAULT, fontItalic_);
    s(SCI_STYLESETFORE, STYLE_DEFAULT, foreground);
    s(SCI_STYLESETBACK, STYLE_DEFAULT, background);
    auto applyStyle = [&](LanguageStyle style,bool special = false) {
        if (!special) style = globalOverrideStyle(std::move(style),settings_);
        if ((style.colorStyle&1) && style.foreground >= 0) s(SCI_STYLESETFORE,style.style,style.foreground);
        if ((style.colorStyle&2) && style.background >= 0) s(SCI_STYLESETBACK,style.style,style.background);
        if (!style.fontName.empty()) s(SCI_STYLESETFONT,style.style,reinterpret_cast<intptr_t>(style.fontName.c_str()));
        if (style.fontSize > 0) s(SCI_STYLESETSIZE,style.style,style.fontSize);
        if (!style.inheritFontStyle) {
            s(SCI_STYLESETBOLD,style.style,style.bold);
            s(SCI_STYLESETITALIC,style.style,style.italic);
            s(SCI_STYLESETUNDERLINE,style.style,style.underline);
        }
    };
    LanguageStyle base; base.style = STYLE_DEFAULT; base.foreground = foreground; base.background = background;
    base.fontName = font; base.fontSize = fontSize_; base.bold = fontWeight_ >= 700; base.italic = fontItalic_;
    base.inheritFontStyle = true;
    for (const auto &style : settings_.styles)
        if (style.lexer == "*" && style.style == STYLE_DEFAULT && (style.name.empty() || style.name == "Default Style"))
            base = style;
    base.colorStyle |= 3;
    applyStyle(base);
    s(SCI_STYLECLEARALL);
    const int comment = 0x008000;
    const int keyword = 0xFF0000;
    const int string = 0x1515A0;
    const int number = 0x800080;
    const auto &lexer = configuration.lexer;
    auto colour = [&](std::initializer_list<int> styles, int value, bool bold = false) {
        for (int number : styles) {
            LanguageStyle style; style.style = number; style.foreground = value; style.colorStyle = 1;
            style.inheritFontStyle = !bold; style.bold = bold;
            style.italic = s(SCI_STYLEGETITALIC,STYLE_DEFAULT); style.underline = s(SCI_STYLEGETUNDERLINE,STYLE_DEFAULT);
            applyStyle(style);
        }
    };
    for (const auto &style : defaultLexerStyles(lexer)) {
        auto value = style; value.inheritFontStyle = !value.bold; value.colorStyle = 1;
        value.italic = s(SCI_STYLEGETITALIC,STYLE_DEFAULT); value.underline = s(SCI_STYLEGETUNDERLINE,STYLE_DEFAULT);
        applyStyle(value);
    }
    if (lexer == "notepadsharp_custom") {
        if (const auto *l = configuration.custom.get()) for (size_t i = 0;i < l->styleCount;++i) {
            if (!l->stylePresent[i]) continue;
            LanguageStyle style; style.style = i; style.foreground = l->colours[i]; style.background = l->backgrounds[i];
            style.colorStyle = l->colorStyle[i]; style.fontName = l->fonts[i]; style.fontSize = l->fontSizes[i];
            style.bold = l->bold[i]; style.italic = l->italic[i]; style.underline = l->underline[i];
            style.inheritFontStyle = l->inheritFontStyle[i]; applyStyle(style);
        }
    }
    else if (lexer == "cpp") { colour({1,2,3,15,17,18,23,24},comment); colour({4},number); colour({5,16},keyword,true); colour({6,7,12,13,20,21,22},string); colour({9},keyword); }
    else if (lexer == "python") { colour({1,12},comment); colour({2},number); colour({5,14},keyword,true); colour({3,4,6,7,13,16,17,18,19},string); }
    else if (lexer == "rust") { colour({1,2,3,4},comment); colour({5},number); colour({6,7,8,9,10,11,12},keyword,true); colour({13,14,15,21,22,23,24,25},string); }
    else if (lexer == "json") { colour({6,7},comment); colour({1},number); colour({11,12},keyword,true); colour({2,3,4},string); }
    else if (lexer == "lua") { colour({1,2,3},comment); colour({4},number); colour({5,13,14,15,16,17,18,19},keyword,true); colour({6,7,8,12},string); }
    else if (lexer == "bash") { colour({2},comment); colour({3},number); colour({4},keyword,true); colour({5,6,11,12,13},string); }
    else if (lexer == "sql") { colour({1,2,3,13,15},comment); colour({4},number); colour({5,16},keyword,true); colour({6,7},string); }
    else if (lexer == "xml" || lexer == "hypertext") { colour({9,20,29},comment); colour({1,2,3,4,11,12,13},keyword,true); colour({5},number); colour({6,7},string); }
    else if (lexer == "css") { colour({9},comment); colour({2,3,4,5,6,12,15,17},keyword); colour({13,14},string); }
    else if (lexer == "markdown") { colour({1,2,3,4,5,6,7,8,9,10,11,12,13,14,15},keyword,true); colour({19,20,21},string); }
    else if (lexer == "yaml") { colour({1},comment); colour({3,4},keyword,true); colour({2},string); }
    if (nfo) {
        LanguageStyle ascii; ascii.style = STYLE_DEFAULT; ascii.foreground = ascii.background = -1;
        ascii.fontName = "Lucida Console"; ascii.fontSize = 10; ascii.inheritFontStyle = true;
        for (const auto &style : settings_.styles) if (style.language == "nfo" && matchesSyntaxStyle(style,lexer,language) &&
            (style.name == "DEFAULT" || style.style == STYLE_DEFAULT)) {
            ascii.foreground = style.foreground; ascii.background = style.background; ascii.colorStyle = style.colorStyle;
            if (!style.fontName.empty()) {
                ascii.fontName = style.fontName;
                if (style.fontSize > 0) ascii.fontSize = style.fontSize;
                if (!style.inheritFontStyle) {
                    ascii.bold = style.bold; ascii.italic = style.italic; ascii.underline = style.underline;
                    ascii.inheritFontStyle = false;
                }
            }
        }
        applyStyle(ascii,true); s(SCI_STYLECLEARALL);
    } else for (bool specific : {false,true})
        for (const auto &style : settings_.styles) if (matchesSyntaxStyle(style,lexer,language) &&
            (!style.language.empty()) == specific) applyStyle(style);
    s(SCI_STYLESETFORE, STYLE_LINENUMBER, 0x606060);
    s(SCI_STYLESETBACK, STYLE_LINENUMBER, 0xF3F3F3);
    const int marginBackground = 0xF3F3F3;
    s(SCI_SETMARGINBACKN,2,marginBackground);
    s(SCI_SETFOLDMARGINCOLOUR,1,marginBackground);
    s(SCI_SETFOLDMARGINHICOLOUR,1,marginBackground);
    s(SCI_SETCARETFORE, foreground);
    s(SCI_SETSELBACK, 1, 0xD8C8B4);
    int selectionForeground = foreground;
    s(SCI_STYLESETFONT, STYLE_LINENUMBER, reinterpret_cast<intptr_t>(font.c_str()));
    for (const auto &style : settings_.styles) if (style.lexer == "*" && style.style != STYLE_DEFAULT) {
        if (style.name == "Global override") continue;
        if (style.name.empty() || style.style >= STYLE_DEFAULT) applyStyle(style,style.style == STYLE_LINENUMBER);
        const auto &name = style.name;
        if (name == "Selected text colour") {
            if ((style.colorStyle&1) && style.foreground >= 0) selectionForeground = style.foreground;
        } else if (name == "Multi-selected text color" && style.background >= 0) s(SCI_SETADDITIONALSELBACK,style.background);
        else if (name == "Multi-edit carets color" && style.foreground >= 0) s(SCI_SETADDITIONALCARETFORE,style.foreground);
        else if (name == "Current line background colour" && style.background >= 0) s(SCI_SETCARETLINEBACK,style.background);
        else if (name == "Edge colour" && style.foreground >= 0) s(SCI_SETEDGECOLOUR,style.foreground);
        else if (name == "White space symbol" && style.foreground >= 0) s(SCI_SETWHITESPACEFORE,true,style.foreground);
        else if (name == "Bookmark margin" && style.background >= 0) s(SCI_SETMARGINBACKN,1,style.background);
        else if (name == "Fold margin") {
            if (style.background >= 0) s(SCI_SETFOLDMARGINCOLOUR,true,style.background);
            if (style.foreground >= 0) s(SCI_SETFOLDMARGINHICOLOUR,true,style.foreground);
        }
    }
    for (int element : {SC_ELEMENT_SELECTION_TEXT,SC_ELEMENT_SELECTION_INACTIVE_TEXT,SC_ELEMENT_SELECTION_ADDITIONAL_TEXT}) {
        if (settings_.selectionSingleForeground)
            s(SCI_SETELEMENTCOLOUR,element,static_cast<uint32_t>(selectionForeground)|UINT32_C(0xff000000));
        else s(SCI_RESETELEMENTCOLOUR,element);
    }
    if (settings_.caretColour >= 0) s(SCI_SETCARETFORE,settings_.caretColour);
    if (settings_.selectionColour >= 0) s(SCI_SETSELBACK,1,settings_.selectionColour);
    for (int indicator : {8,20,21,22,23,24,25}) {
        const int colour = themeIndicatorColour(settings_,indicator,-1);
        if (colour >= 0) s(SCI_INDICSETFORE,indicator,colour);
    }
}

void App::applyView(int doc) {
    auto s = [&](unsigned msg, uintptr_t w = 0, intptr_t l = 0) {
        return sendTo(doc, msg, w, l);
    };
    s(SCI_SETWRAPMODE, wrap_ ? SC_WRAP_WORD : SC_WRAP_NONE);
    s(SCI_SETVIEWWS, whitespace_ ? SCWS_VISIBLEALWAYS : SCWS_INVISIBLE);
    s(SCI_SETVIEWEOL, eolVisible_ ? 1 : 0);
    const auto *document = findDoc(doc);
    const auto syntax = syntaxForDocument(doc);
    const auto language = syntaxThemeLanguage(syntax.properties,syntax.lexer);
    s(SCI_SETINDENTATIONGUIDES,indentationGuideMode(language,settings_.indentGuides));
    s(SCI_SETWRAPVISUALFLAGS,settings_.wrapSymbols ? SC_WRAPVISUALFLAG_END : SC_WRAPVISUALFLAG_NONE);
    s(SCI_SETMARGINLEFT,0,settings_.paddingLeft);
    s(SCI_SETMARGINRIGHT,0,settings_.paddingRight);
    auto viewSettings = settings_;
    if (document) viewSettings.changeHistory = document->changeHistorySetting;
    applyPortableViewPreferences(s,viewSettings);
    applySyntaxIndent(s,syntax,settings_);
    const intptr_t unit = s(SCI_TEXTWIDTH, STYLE_LINENUMBER, reinterpret_cast<intptr_t>("9"));
    s(SCI_SETMARGINWIDTHN, 1, settings_.bookmarkMargin ? unit + 8 : 0);
    host_.updateLineNumberMargins(doc,lineNumbers_,settings_.lineNumberDynamicWidth);
}

void App::applyLexer(Doc &doc) {
    const auto configuration = syntaxForPath(documentIdentity(doc),doc.language,doc.customLanguage);
    doc.lexer = configuration.lexer;
    doc.syntaxLanguage = syntaxThemeLanguage(configuration.properties,configuration.lexer);
    doc.navigationLanguage.clear();
    for (const auto &p : configuration.properties)
        if (p.first == "notepadsharp.navigation.language") doc.navigationLanguage = p.second;
    doc.keywords = configuration.keywords[0];
    configureSyntaxEditor([&](unsigned msg,uintptr_t w,intptr_t l) { return sendTo(doc.id,msg,w,l); },configuration);
}

SyntaxConfiguration App::syntaxForDocument(int id) {
    const auto *doc = findDoc(id);
    return doc ? syntaxForPath(documentIdentity(*doc),doc->language,doc->customLanguage) : SyntaxConfiguration{};
}
SyntaxConfiguration App::syntaxForPath(const std::string &path,int language,const std::string &manual) const {
    const bool automatic = language < 0 || language == 0;
    std::string associatedIdentity,associatedLexer;
    if (automatic) {
        language = -1;
        const auto fallback = themeLanguageForPath(path,languageFor(path).lexer);
        const auto associated = languageForExtensions(settings_,path,fallback);
        if (associated != fallback) {
            language = languageChoiceForIdentity(associated);
            associatedIdentity = associated; associatedLexer = themeLexerForLanguage(associated);
        }
    }
    auto lang = languageFor(language >= 0 && language < languageChoiceCount ? languageChoices[language].example : path);
    if (language >= 0 && language < languageChoiceCount && *languageChoices[language].lexer)
        lang = {languageChoices[language].lexer};
    if (!associatedLexer.empty()) lang = {associatedLexer.c_str()};
    SyntaxConfiguration configuration;
    configuration.lexer = lang.lexer;
    const auto identity = associatedIdentity.empty() ? themeLanguageForPath(language >= 0 && language < languageChoiceCount ?
        languageChoices[language].example : path,configuration.lexer) : associatedIdentity;
    const auto defaults = lexerKeywordDefaults(configuration.lexer,identity,&settings_);
    for (size_t i = 0;i < configuration.keywords.size();++i)
        configuration.keywords[i] = i < defaults.size() ? defaults[i] : std::string();
    if (language < 0 || !manual.empty()) if (const auto *custom = manual == customLanguageTemplateKey ?
        &customLanguageTemplate_ : customLanguageFor(customLanguages_,path,manual)) {
        configuration.custom = std::make_shared<CustomLanguage>(*custom);
        configuration.lexer = "notepadsharp_custom"; configuration.keywords[0] = custom->keywords;
    }
    configuration.properties.emplace_back("notepadsharp.navigation.language",navigationLanguage(
        language >= 0 && language < languageChoiceCount ? languageChoices[language].example : path,configuration.lexer,
        configuration.custom ? configuration.custom->name : ""));
    configuration.properties.emplace_back("notepadsharp.theme.language",identity);
    configuration.properties.emplace_back("notepadsharp.language.automatic",automatic && manual.empty() ? "1" : "0");
    configuration.properties.emplace_back("notepadsharp.udl.revision",std::to_string(customLanguageRevision_));
    if (manual == customLanguageTemplateKey) configuration.properties.emplace_back("notepadsharp.udl.template","1");
    if (identity == "json5") configuration.properties.emplace_back("lexer.json.allow.comments","1");
    if (configuration.lexer == "hypertext") configuration.properties.emplace_back("asp.default.language","2");
    if (configuration.lexer == "xml") configuration.properties.emplace_back("lexer.xml.allow.scripts","0");
    if (identity == "jsp") configuration.properties.emplace_back("asp.default.language","4");
    for (size_t n = 0;n < configuration.keywords.size();++n)
        configuration.properties.emplace_back("notepadsharp.theme.base."+std::to_string(n),configuration.keywords[n]);
    return themedSyntax(languagePreferences(std::move(configuration)));
}

SyntaxConfiguration App::languagePreferences(SyntaxConfiguration configuration) const {
    const auto indent = effectiveLanguageIndent(settings_,syntaxThemeLanguage(configuration.properties,configuration.lexer));
    configuration.tabWidth = indent.tabWidth;
    configuration.properties.erase(std::remove_if(configuration.properties.begin(),configuration.properties.end(),
        [](const auto &p) { return p.first.rfind("notepadsharp.indent.",0) == 0 || p.first == "sql.backslash.escapes"; }),
        configuration.properties.end());
    if (configuration.lexer == "sql")
        configuration.properties.emplace_back("sql.backslash.escapes",settings_.sqlBackslashEscapes ? "1" : "0");
    configuration.properties.emplace_back("notepadsharp.indent.useTabs",indent.useTabs ? "1" : "0");
    configuration.properties.emplace_back("notepadsharp.indent.backspaceUnindent",indent.backspaceUnindent ? "1" : "0");
    return configuration;
}

SyntaxConfiguration App::themedSyntax(SyntaxConfiguration configuration) const {
    const auto identity = syntaxThemeLanguage(configuration.properties,configuration.lexer);
    const bool managed = !configuration.custom && std::any_of(configuration.properties.begin(),configuration.properties.end(),
        [](const auto &p) { return p.first == "notepadsharp.theme.base.0"; });
    if (managed) {
        const auto words = lexerKeywordDefaults(configuration.lexer,identity,&settings_);
        for (size_t n = 0;n < configuration.keywords.size();++n)
            configuration.keywords[n] = n < words.size() ? words[n] : std::string();
    }
    for (size_t n = 0;n < configuration.keywords.size();++n)
        for (auto &p : configuration.properties) if (p.first == "notepadsharp.theme.base."+std::to_string(n)) {
            if (managed) p.second = configuration.keywords[n];
            configuration.keywords[n] = p.second;
        }
    configuration.properties.erase(std::remove_if(configuration.properties.begin(),configuration.properties.end(),
        [](const auto &p) { return p.first.rfind("notepadsharp.substyle.",0) == 0; }),configuration.properties.end());
    for (const auto &group : syntaxSubstyleGroups(configuration))
        for (int n = 0;n < group.count;++n) {
            const auto index = group.first+n;
            configuration.properties.emplace_back("notepadsharp.substyle."+group.language+"."+std::to_string(index),
                languageSubstyleKeywords(group.language,index,settings_));
        }
    for (const auto &style : settings_.styles) if (matchesLanguageStyle(style,configuration.lexer,identity) &&
        style.keywordClass >= 0 && !style.keywords.empty()) {
        int index = style.keywordClass;
        if (index >= 9) continue;
        if (managed) continue; // Already combined before language-specific keyword remapping.
        // Original setCppLexer maps types to list1 and global classes to list3.
        if (configuration.lexer == "cpp") {
            if (index == 2) index = 1; else if (index == 1) index = 3; else if (index == 3) index = 2;
        }
        if (index < int(configuration.keywords.size())) {
            auto &words = configuration.keywords[index];
            if (!words.empty()) words += ' ';
            words += style.keywords;
        }
    }
    return configuration;
}

void App::configureSyntaxEditor(const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &send,
    const SyntaxConfiguration &configuration) const {
    Scintilla::ILexer5 *lexer = configuration.custom ? createCustomLexer(*configuration.custom,
        {static_cast<size_t>(settings_.resources.udlNesting),static_cast<size_t>(settings_.resources.udlStates)}) :
        createLanguageLexer(configuration.lexer,
            {static_cast<size_t>(settings_.resources.udlNesting),static_cast<size_t>(settings_.resources.udlStates)});
    if (!lexer) {
        lexer = CreateLexer("null");
    }
    send(SCI_CLEARDOCUMENTSTYLE,0,0);
    send(SCI_SETILEXER,0,reinterpret_cast<intptr_t>(lexer));
    for (size_t i = 0;i < configuration.keywords.size();++i)
        send(SCI_SETKEYWORDS,i,reinterpret_cast<intptr_t>(configuration.keywords[i].c_str()));
    for (const auto &property : configuration.properties)
        send(SCI_SETPROPERTY,reinterpret_cast<uintptr_t>(property.first.c_str()),reinterpret_cast<intptr_t>(property.second.c_str()));
    configureSyntaxSubstyles(lexer,configuration);
    applySyntaxIndent(send,configuration,settings_);
    themeSyntaxEditor(send,configuration);
    send(SCI_COLOURISE,0,-1);
}

void App::configure(Doc &doc) {
    doc.changeHistorySetting = settings_.changeHistory;
    sendTo(doc.id, SCI_INDICSETSTYLE, 8, INDIC_ROUNDBOX);
    sendTo(doc.id, SCI_INDICSETFORE, 8, 0x00BFFF);
    sendTo(doc.id, SCI_SETCODEPAGE, SC_CP_UTF8);
    host_.initializeEditorDirection(doc.id,settings_);
    sendTo(doc.id, SCI_SETEOLMODE, settings_.defaultEol < 0 ? host_.defaultEol() : settings_.defaultEol);
    auto zoomSettings = settings_; zoomSettings.zoom = zoom_;
    host_.initializeEditorZoom(doc.id,zoomSettings);
    doc.encoding = settings_.defaultEncoding;
    doc.savedEncoding = doc.encoding;
    sendTo(doc.id, SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
    sendTo(doc.id, SCI_SETMARGINTYPEN, 1, SC_MARGIN_SYMBOL);
    sendTo(doc.id, SCI_SETMARGINMASKN, 1, 1);
    sendTo(doc.id, SCI_SETMARGINSENSITIVEN, 1, 1);
    sendTo(doc.id, SCI_MARKERDEFINE, 0, SC_MARK_BOOKMARK);
    sendTo(doc.id, SCI_MARKERSETBACK, 0, 0xD77800);
    sendTo(doc.id, SCI_SETMULTIPLESELECTION, 1);
    sendTo(doc.id, SCI_SETVIRTUALSPACEOPTIONS, SCVS_RECTANGULARSELECTION);
    sendTo(doc.id, SCI_SETADDITIONALSELECTIONTYPING, 1);
    sendTo(doc.id, SCI_SETMULTIPASTE, SC_MULTIPASTE_EACH);
    sendTo(doc.id, SCI_SETMARGINTYPEN, 3, SC_MARGIN_SYMBOL);
    sendTo(doc.id, SCI_SETMARGINMASKN, 3, SC_MASK_FOLDERS);
    sendTo(doc.id, SCI_SETMARGINSENSITIVEN, 3, 1);
    sendTo(doc.id, SCI_SETAUTOMATICFOLD, SC_AUTOMATICFOLD_SHOW | SC_AUTOMATICFOLD_CHANGE);
    sendTo(doc.id, SCI_SETTABWIDTH, settings_.tabWidth);
    sendTo(doc.id, SCI_SETUSETABS, settings_.useTabs);
    sendTo(doc.id, SCI_SETINDENT, settings_.tabWidth);
    sendTo(doc.id, SCI_SETMODEVENTMASK, SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT);
    applyLexer(doc);
    applyView(doc.id);
    sendTo(doc.id, SCI_SETSAVEPOINT);
    doc.modified = false;
}

void App::touchTitles() {
    for (const Doc &doc : docs_) {
        host_.setTabTitle(doc.id, displayName(doc));
        host_.setTabDecoration(doc.id,doc.pinned,doc.tabColor);
    }
    if (const Doc *doc = active()) {
        host_.setWindowTitle(documentWindowTitle(doc->path,bufferName(*doc),
            doc->modified,settings_.shortTitleBar));
    } else {
        host_.setWindowTitle("NotepadSharp");
    }
    updateStatus();
}

void App::updateStatus() {
    Doc *doc = active();
    if (!doc) {
        host_.setStatus("");
        return;
    }
    const intptr_t pos = send(SCI_GETCURRENTPOS);
    const int line = static_cast<int>(send(SCI_LINEFROMPOSITION, pos)) + 1;
    const int col = static_cast<int>(send(SCI_GETCOLUMN, pos));
    const int eol = static_cast<int>(send(SCI_GETEOLMODE));
    const char *eolName = eol == SC_EOL_CRLF ? "CRLF" : eol == SC_EOL_CR ? "CR" : "LF";
    const char *insert = send(SCI_GETOVERTYPE) ? "OVR" : "INS";
    std::ostringstream status;
    status << "行 " << line << "，列 " << col << "    " << doc->encoding << "    " << eolName
           << "    " << doc->lexer << "    " << insert;
    if (doc->monitoring) status << "    监视中";
    if (doc->diskChanged) status << "    磁盘已变更";
    if (send(SCI_GETREADONLY)) status << "    只读";
    if (macroRecording()) status << "    宏录制中";
    if (wrap_) status << "    换行";
    host_.setStatus(status.str());
}

void App::adoptSearchHistory(const SearchHistory &history) {
    if (!validSearchHistory(history)) return;
    searchHistory_ = history; find_ = searchRequestFromHistory(history);
}
void App::start(bool restoreSession) {
    suppressSession_ = !restoreSession;
    const auto directory = host_.stateDirectory();
    EditorSettings persisted;
    const bool hasSettings = !directory.empty() && loadSettings(
        (std::filesystem::u8path(directory) / "settings.nsp").u8string(), persisted);
    if (hasSettings) settings_ = persisted;
    if (!directory.empty()) {
        SearchHistory history;
        if (loadSearchHistory((std::filesystem::u8path(directory)/"search.nsh").u8string(),history))
            adoptSearchHistory(history);
    }
    if (!directory.empty()) {
        std::string error;
        customLanguageLoadFailed_ = !loadUdlDirectory(directory,customLanguages_,customLanguageSources_,error,settings_.resources);
        if (customLanguageLoadFailed_) host_.alert("自定义语言目录加载失败："+error);
        loadScriptPlugins((std::filesystem::u8path(directory)/"plugins.nse").u8string(),scriptPlugins_);
    }
    bool restored = false;
    if (!directory.empty() && acquireStateLock()) {
        if (restoreSession && settings_.restoreSession) {
            restored = settings_.snapshotMode &&
                readState((std::filesystem::u8path(directory) / "recovery.nss").u8string(), false);
            if (!restored) restored = readState((std::filesystem::u8path(directory) / "session.nss").u8string(), false);
        }
    }
    if (!directory.empty()) loadMacroLibrary();
    if (hasSettings) setSettings(persisted);
    if (!restored) onCommand(CmdNew);
}

void App::openPath(const std::string &path,bool interactive) {
    for (const Doc &doc : docs_) {
        std::error_code ec;
        if (!doc.path.empty() && std::filesystem::equivalent(std::filesystem::u8path(path), std::filesystem::u8path(doc.path), ec) && !ec) { rememberFile(path); onTabChanged(doc.id); return; }
    }
    const auto route = host_.routeOpen(path,interactive);
    if (route == OpenRoute::Cancelled) return;
    if (route == OpenRoute::Handled) { rememberFile(path); return; }
    std::string error;
    std::string data = readFile(path,error,route == OpenRoute::FullText ? fullTextLimit : DiskDocument::NormalLimit);
    if (!error.empty()) {
        host_.alert(error);
        if (docs_.empty()) {
            onCommand(CmdNew);
        }
        return;
    }
    std::string decoded, encoding;
    if (!decodeWithPreferences(data, settings_, decoded, encoding, error)) { host_.alert(error); return; }
    const auto detection = TextEncoding::detect(data);
    if (settings_.detectEncoding && detection.uncertain) {
        std::ostringstream note;
        note << "编码推测：" << encoding << "（可信度 " << detection.confidence
             << "%）。旧编码无法保证自动识别准确；可用“按指定编码重新载入”修正。";
        if (!detection.candidates.empty()) {
            note << "\n候选：";
            for (const auto &candidate : detection.candidates)
                note << candidate.encoding << ' ' << candidate.confidence << "%  ";
        }
        host_.alert(note.str());
    }
    const auto originalHash = diskHash(data);
    data = std::move(decoded);
    if (docs_.size() == 1 && docs_[0].path.empty() && !docs_[0].modified && !docs_[0].transient && sendTo(docs_[0].id, SCI_GETLENGTH) == 0) {
        // Reuse the initial empty document.
        onTabChanged(docs_[0].id);
    } else {
        onCommand(CmdNew);
    }
    Doc *doc = active();
    if (!doc) {
        return;
    }
    send(SCI_SETCODEPAGE, SC_CP_UTF8);
    const auto collectingUndo = send(SCI_GETUNDOCOLLECTION);
    const auto changeHistory = send(SCI_GETCHANGEHISTORY);
    send(SCI_SETCHANGEHISTORY,0);
    send(SCI_SETUNDOCOLLECTION,0);
    send(SCI_SETREADONLY,0);
    send(SCI_SETSTATUS,SC_STATUS_OK);
    send(SCI_CLEARALL);
    send(SCI_ADDTEXT, data.size(), reinterpret_cast<intptr_t>(data.data()));
    const bool loaded = send(SCI_GETSTATUS) == SC_STATUS_OK && send(SCI_GETLENGTH) == intptr_t(data.size());
    if (!loaded) {
        send(SCI_SETSTATUS,SC_STATUS_OK);
        send(SCI_CLEARALL);
    }
    send(SCI_SETUNDOCOLLECTION,collectingUndo);
    send(SCI_EMPTYUNDOBUFFER);
    send(SCI_SETSAVEPOINT);
    send(SCI_SETCHANGEHISTORY,changeHistory);
    if (!loaded) {
        applyReadOnly(*doc);
        host_.alert("编辑器未能载入完整文件，原文件未修改。请使用分页编辑。");
        return;
    }
    doc->encoding = encoding;
    doc->savedEncoding = encoding;
    doc->originalCharset = settings_.detectEncoding && TextEncoding::codecName(encoding).compare(0,4,"UTF-") != 0;
    doc->savedDiskHash = originalHash; doc->savedDiskHashKnown = true;
    doc->path = path; doc->bufferName.clear(); doc->tabRenamed = false;
    doc->language = -1; doc->languageFromMenu = false; doc->customLanguage.clear();
    observeDisk(*doc); rememberFile(path);
    applyReadOnly(*doc);
    doc->modified = false;
    send(SCI_SETEOLMODE,firstLineEnding(data,settings_.defaultEol < 0 ? host_.defaultEol() : settings_.defaultEol));
#ifdef _WIN32
    // Only opt in for very long lines. Scintilla caps the worker count at
    // hardware concurrency and checks the surface supports thread-safe metrics.
    send(SCI_SETLAYOUTTHREADS,hasLongLines(data.size(),send(SCI_GETLINECOUNT)) ? 4 : 1);
#endif
    applyLexer(*doc);
    applyView(doc->id);
    gotoPosition(0);
    if (monitoringMode_ && !restoring_) startMonitoring(*doc);
    touchTitles();
}

void App::saveModifiedFilesOnTimer() {
    if (savingForbidden_ || restoring_ || playingMacro_ || macroRecording()) return;
    std::vector<int> ids;
    for (const auto &doc : docs_) if (doc.modified && !doc.path.empty()) ids.push_back(doc.id);
    size_t skipped = 0, saved = 0;
    for (const int id : ids) {
        auto *doc = findDoc(id);
        if (!doc || !doc->modified || doc->path.empty()) continue;
        if (doc->transient || doc->absentPlaceholder || doc->monitoring || doc->userReadOnly ||
            doc->fileReadOnly || !doc->savedDiskHashKnown || doc->diskChanged || diskChanged(*doc) ||
            sendTo(id,SCI_GETREADONLY) || !save(*doc,false,true)) ++skipped;
        else ++saved;
    }
    if (saved || skipped) host_.setStatus("定时保存 "+std::to_string(saved)+" 个文件，跳过 "+
        std::to_string(skipped)+" 个只读、已变化或无法写入的文件。");
}

bool App::save(Doc &doc, bool forceDialog,bool periodic) {
    if (savingForbidden_) {
        host_.alertMessage(nativeMessage(settings_,"FullReadOnlySavingForbidden","保存失败","此实例启动时禁止保存。"));
        return false;
    }
    std::string path = doc.path;
    if (forceDialog || path.empty()) {
        path = host_.promptSavePath(bufferName(doc));
        if (path.empty()) {
            return false;
        }
    }
    const intptr_t length = sendTo(doc.id, SCI_GETLENGTH);
    std::string data(static_cast<size_t>(length + 1), '\0');
    sendTo(doc.id, SCI_GETTEXT, static_cast<uintptr_t>(length + 1), reinterpret_cast<intptr_t>(data.data()));
    data.resize(static_cast<size_t>(length));
    std::string error;
    std::error_code compareError;
    const bool samePath = !doc.path.empty() && std::filesystem::equivalent(std::filesystem::u8path(path), std::filesystem::u8path(doc.path), compareError);
    if (doc.absentPlaceholder && (path == doc.path || (samePath && !compareError))) {
        host_.alertMessage(nativeMessage(settings_,"ReadOnlyFileCannotBeSaved","只读文件无法保存",
            "这是暂时不可访问文件的空白只读标签。请先重新载入文件，或另存为其它路径。",0,&path));
        return false;
    }
    if ((path == doc.path || (samePath && !compareError)) && (doc.diskChanged || diskChanged(doc) || diskContentChanged(doc))) {
        if (periodic || !host_.askOverwriteExternal(nativeMessage(settings_,"ConfirmOverwriteExternal","确认覆盖外部修改",
            "磁盘上的文件已被修改或移除。是否仍用编辑器内容覆盖？\n$STR_REPLACE$",0,&path))) return false;
    }
    std::string encoded;
    if (!TextEncoding::encodeEditorText(data, doc.encoding, encoded, error)) { if (!periodic) host_.alert(error); return false; }
    if (!writeDocumentFile(path, encoded, doc, error,periodic)) {
        if (periodic) return false;
        bool readOnly = false; std::string attributeError;
        if (fileReadOnly(path,readOnly,attributeError) && readOnly)
            host_.alertMessage(nativeMessage(settings_,"ReadOnlyFileCannotBeSaved","只读文件无法保存",error,0,&path));
        else host_.alert(error);
        return false;
    }
    // Saving the same plain-text file does not change its lexer or view.
    // Resetting either forces another full layout of a long line on repaint.
    const bool keepLayout = !periodic && doc.path == path && doc.lexer == "null" &&
        hasLongLines(data.size(),sendTo(doc.id,SCI_GETLINECOUNT));
    if (doc.path != path && !doc.languageFromMenu) { doc.language = -1; doc.customLanguage.clear(); }
    doc.path = path;
    if (!periodic) { doc.bufferName.clear(); doc.tabRenamed = false; doc.absentPlaceholder = false; }
    observeDisk(doc);
    if (!periodic) rememberFile(path);
    doc.savedEncoding = doc.encoding;
    doc.savedDiskHash = diskHash(encoded); doc.savedDiskHashKnown = true;
    sendTo(doc.id, SCI_SETSAVEPOINT);
    doc.modified = false;
    if (!periodic && !keepLayout) { applyLexer(doc); applyView(doc.id); }
    applyReadOnly(doc);
    touchTitles();
    checkpoint();
    return true;
}

bool App::confirmClose(Doc &doc) {
    if (doc.path.empty() && !sendTo(doc.id,SCI_GETLENGTH)) return true;
    if (!doc.modified) {
        return true;
    }
    const SaveChoice choice = host_.askSave(displayName(doc));
    if (choice == SaveChoice::Cancel) {
        return false;
    }
    if (choice == SaveChoice::Discard) {
        return true;
    }
    return save(doc, false);
}

bool App::confirmSaveAll(size_t dirtyTabs,bool currentDirty) {
    if (!dirtyTabs) return false;
    if ((dirtyTabs == 1 && currentDirty) || !settings_.saveAllConfirm) return true;
    const auto choice = host_.askSaveAll(dirtyTabs);
    if (choice == SaveAllChoice::Cancel) return false;
    if (choice == SaveAllChoice::SaveWithoutAsking) {
        settings_.saveAllConfirm = false;
        if (stateLock_ != -1 && !host_.stateDirectory().empty()) {
            const auto path = (std::filesystem::u8path(host_.stateDirectory())/"settings.nsp").u8string();
            if (!saveSettings(path,settings())) host_.alert("设置写入失败。");
        }
    }
    return true;
}

bool App::saveAll(bool confirm) {
    size_t dirty = 0;
    for (const auto &doc : docs_) if (!doc.transient && doc.modified) ++dirty;
    if (confirm && !confirmSaveAll(dirty,active() && active()->modified)) return false;
    bool saved = true;
    // Notepad++ continues through the other files if one Save As is cancelled.
    for (auto &doc : docs_) if (!doc.transient && doc.modified)
        if (!save(doc,false)) saved = false;
    return saved;
}

void App::closeActive() {
    if (const auto *doc = active()) closeDocument(doc->id,true);
}

void App::closeDocument(int id,bool confirm) {
    Doc *doc = findDoc(id);
    if (!doc) {
        return;
    }
    if (confirm && !confirmClose(*doc)) {
        return;
    }
    doc = findDoc(id);
    if (!doc) return;
    onTabChanged(id);
    doc = findDoc(id);
    if (!doc) return;
    if (!doc->path.empty() && !doc->transient) { closedFiles_.push_back(doc->path); if (closedFiles_.size() > 20) closedFiles_.erase(closedFiles_.begin()); }
    searchHits_.clear(); searchHitIndex_ = -1;
    host_.invalidateSearchResults();
    docs_.erase(docs_.begin() + active_);
    active_ = docs_.empty() ? -1 : std::min(active_,static_cast<int>(docs_.size())-1);
    host_.destroyEditor(id);
    if (docs_.empty()) {
        if (!host_.hasSpecialEditors()) {
            onCommand(CmdNew);
            if (settings_.quitOnEmpty) host_.quit();
        }
        checkpoint();
        return;
    }
    if (active_ >= static_cast<int>(docs_.size())) {
        active_ = static_cast<int>(docs_.size()) - 1;
    }
    if (active()) { moveMacroRecording(active()->id); host_.showEditor(active()->id); }
    touchTitles();
    checkpoint();
}

void App::closeUnchangedDocument(int id) {
    auto *doc = findDoc(id);
    if (!doc || (doc->modified && !(doc->path.empty() && !sendTo(id,SCI_GETLENGTH)))) return;
    onTabChanged(id);
    closeActive();
}

void App::refreshView() {
    for (const Doc &doc : docs_) { applyTheme(doc.id); applyView(doc.id); }
}

int App::languageSelection() const {
    return active_ >= 0 && active_ < static_cast<int>(docs_.size()) ? std::max(0, docs_[active_].language) : 0;
}

void App::onCommand(Command command) {
    bool recorded = false;
    if ((command == CmdFindNext || command == CmdFindPrev) && !find_.find.empty()) {
        auto query = find_;
        query.action = command == CmdFindNext ? FindAction::Next : FindAction::Previous;
        query.cancelled = false;
        recorded = recordSearch(query);
    } else recorded = recordApplicationCommand(command);
    MacroCaptureGuard capture(*this,recorded);
    if ((command == CmdNextTab || command == CmdPrevTab) && host_.windowCommand(command)) return;
    if ((command >= CmdOpenUrl && command <= CmdSearchEngine) || (command >= CmdBrowserFirefox && command <= CmdBrowserIE)) {
        if (!host_.fileCommand(command)) host_.alert("浏览器操作需要由主窗口执行。");
        return;
    }
    if ((command >= CmdOpenSelectedFile && command <= CmdLoadNewInstance) ||
        command == CmdOpenTerminal || command == CmdOpenPowerShell) {
        if (!host_.fileCommand(command)) host_.alert("文件与实例操作需要由主窗口执行。");
        return;
    }
    if ((command >= CmdFocusProjectPanel1 && command <= CmdFocusDocumentList) ||
        (command >= CmdTab1 && command <= CmdPreviousDocumentSwitcher) || command == CmdTabDropdown ||
        (command >= CmdTabMoveFirst && command <= CmdTabMoveLast) ||
        (command >= CmdOriginalWindowTabBase && command <= CmdOriginalWindowTabLast)) {
        if (!host_.windowCommand(command)) host_.alert("标签与窗口操作需要由主窗口执行。");
        return;
    }
    if (documentToolCommand(command)) return;
    if (command >= CmdRecentBase && command < CmdRecentBase + recentFileMaximum) {
        const size_t i = command - CmdRecentBase;
        if (i < recentFiles_.size()) { const auto path = recentFiles_[i]; openPath(path); }
        return;
    }
    if (command >= CmdLanguageBase && command < CmdLanguageBase + languageChoiceCount) {
        if (auto *doc = active(); doc && !doc->transient) {
            if (completionJob_) completionJob_->progress.cancel = true;
            completionCapture_.reset(); pendingCompletion_ = false;
            apiDoc_ = 0;
            doc->language = command == CmdLanguageBase ? -1 : command - CmdLanguageBase;
            doc->languageFromMenu = command != CmdLanguageBase;
            doc->customLanguage.clear();
            applyLexer(*doc); applyView(doc->id); updateStatus();
        }
        return;
    }
    if (recordingDoc_ && command == CmdLoadSession) stopMacro();
    if (extraCommand(command)) return;
    if (command >= CmdFontSizeBase + 6 && command <= CmdFontSizeBase + 72) {
        fontSize_ = command - CmdFontSizeBase; refreshView(); return;
    }
    if (command >= CmdFontWeightBase && command < CmdFontWeightBase + 8) {
        fontWeight_ = 100 * (command - CmdFontWeightBase + 1); refreshView(); return;
    }
    switch (command) {
    default: break; // Additional commands are handled by extraCommand().
    case CmdClearRecentFiles:
        recentFiles_.clear(); checkpoint(); break;
    case CmdOpenAllRecentFiles: {
        const auto files = recentFiles_;
        for (const auto &path : files) openPath(path);
        break;
    }
    case CmdDefaultCustomLanguage: chooseCustomLanguage(customLanguageTemplateKey); break;
    case CmdPinTab:
        if (auto *doc = active()) { doc->pinned = !doc->pinned; touchTitles(); checkpoint(); }
        break;
    case CmdTabColorNone: case CmdTabColor1: case CmdTabColor2: case CmdTabColor3: case CmdTabColor4: case CmdTabColor5: {
        setTabColor(command == CmdTabColorNone ? -1 : TabColours::palette(command-CmdTabColor1)); break;
    }
    case CmdRenameFile: {
        const auto *doc = active(); if (!doc || doc->transient) break;
        if (doc->path.empty()) {
            std::string name;
            if (host_.promptRenameTab(bufferName(*doc),name)) renameActiveTab(name);
            break;
        }
        const auto path = host_.promptSavePath(fileNameOf(doc->path),CmdRenameFile);
        if (!path.empty()) renameActiveFile(path); break;
    }
    case CmdDeleteFile: deleteActiveFile(); break;
    case CmdCompletePath: completePath(); break;
    case CmdNew: {
        Doc doc;
        doc.bufferName = nextUntitledName();
        doc.language = settings_.defaultLanguage ? settings_.defaultLanguage : -1;
        doc.id = host_.createEditor();
        docs_.push_back(doc);
        active_ = static_cast<int>(docs_.size()) - 1;
        configure(docs_.back());
        moveMacroRecording(doc.id);
        if (globalReadOnly_) setUserReadOnly(doc.id,true);
        host_.showEditor(doc.id);
        touchTitles();
        break;
    }
    case CmdOpen: {
        for(const auto &path:host_.promptOpenPaths()) if(!path.empty()) openPath(path);
        break;
    }
    case CmdSave:
        if (Doc *doc = active()) {
            save(*doc, false);
        }
        break;
    case CmdSaveAs:
        if (Doc *doc = active()) {
            save(*doc, true);
        }
        break;
    case CmdClose:
        closeActive();
        break;
    case CmdExit: host_.quit(); break;
    case CmdSaveAll:
        if (!host_.saveAllEditors()) saveAll();
        break;
    case CmdCloseAll:
        closeGroup(command);
        break;
    case CmdFontItalic: fontItalic_ = !fontItalic_; refreshView(); break;
    case CmdMenuIndent: case CmdMenuUnindent:
        executeMenuIndent(command == CmdMenuIndent,
            [this](unsigned m,uintptr_t w,intptr_t l) { return send(m,w,l); });
        break;
    case CmdDuplicateLine: send(SCI_SELECTIONDUPLICATE); break;
    case CmdDeleteLine: send(SCI_LINEDELETE); break;
    case CmdMoveLineUp: send(SCI_MOVESELECTEDLINESUP); break;
    case CmdMoveLineDown: send(SCI_MOVESELECTEDLINESDOWN); break;
    case CmdUpperCase: send(SCI_UPPERCASE); break;
    case CmdLowerCase: send(SCI_LOWERCASE); break;
    case CmdTrimTrailing: {
        send(SCI_BEGINUNDOACTION);
        for (intptr_t line = send(SCI_GETLINECOUNT); line-- > 0;) {
            const intptr_t start = send(SCI_POSITIONFROMLINE, line);
            const intptr_t end = send(SCI_GETLINEENDPOSITION, line);
            intptr_t trim = end;
            while (trim > start) {
                const auto ch = send(SCI_GETCHARAT, trim - 1);
                if (ch != ' ' && ch != '\t') break;
                --trim;
            }
            if (trim != end) send(SCI_DELETERANGE, trim, end - trim);
        }
        send(SCI_ENDUNDOACTION); break;
    }
    case CmdEolCRLF: case CmdEolLF: case CmdEolCR: {
        const int mode = command == CmdEolCRLF ? SC_EOL_CRLF : command == CmdEolLF ? SC_EOL_LF : SC_EOL_CR;
        send(SCI_BEGINUNDOACTION); send(SCI_CONVERTEOLS, mode); send(SCI_ENDUNDOACTION);
        send(SCI_SETEOLMODE, mode); updateStatus(); break;
    }
    case CmdToggleBookmark: {
        const auto line = send(SCI_LINEFROMPOSITION, send(SCI_GETCURRENTPOS));
        send((send(SCI_MARKERGET, line) & 1) ? SCI_MARKERDELETE : SCI_MARKERADD, line, 0); break;
    }
    case CmdNextBookmark: case CmdPrevBookmark: {
        const auto line = send(SCI_LINEFROMPOSITION, send(SCI_GETCURRENTPOS));
        const bool next = command == CmdNextBookmark;
        intptr_t found = !next && line == 0 ? -1 : send(next ? SCI_MARKERNEXT : SCI_MARKERPREVIOUS, next ? line + 1 : line - 1, 1);
        if (found < 0) found = send(next ? SCI_MARKERNEXT : SCI_MARKERPREVIOUS, next ? 0 : send(SCI_GETLINECOUNT) - 1, 1);
        if (found >= 0) send(SCI_GOTOLINE, found);
        break;
    }
    case CmdClearBookmarks: send(SCI_MARKERDELETEALL, 0); break;
    case CmdNextChange: case CmdPrevChange: {
        const auto line = nextChangedLine([&](unsigned m,uintptr_t w,intptr_t l) { return send(m,w,l); },command == CmdPrevChange);
        if (line >= 0) { send(SCI_ENSUREVISIBLEENFORCEPOLICY,line); send(SCI_GOTOLINE,line); }
        break;
    }
    case CmdClearChangeHistory: {
        const auto caret = send(SCI_GETCURRENTPOS),flags = send(SCI_GETCHANGEHISTORY);
        send(SCI_EMPTYUNDOBUFFER); send(SCI_SETCHANGEHISTORY,0); send(SCI_SETCHANGEHISTORY,flags);
        send(SCI_GOTOPOS,caret); break;
    }
    case CmdFoldAll: send(SCI_FOLDALL, SC_FOLDACTION_CONTRACT); break;
    case CmdUnfoldAll: send(SCI_FOLDALL, SC_FOLDACTION_EXPAND); break;
    case CmdFontSizeBase: case CmdFontWeightBase: break;
    case CmdUndo: send(SCI_UNDO); break;
    case CmdRedo: send(SCI_REDO); break;
    case CmdCut:
        if (settings_.lineCopyWithoutSelection || !send(SCI_GETSELECTIONEMPTY)) send(SCI_CUT);
        break;
    case CmdAllSymbols: {
        auto candidate = settings();
        candidate.whitespace = candidate.eolVisible = candidate.nonPrinting = candidate.controlCharacters =
            !(whitespace_ && eolVisible_ && candidate.nonPrinting && candidate.controlCharacters);
        setSettings(candidate); break;
    }
    case CmdCopy:
        send(settings_.lineCopyWithoutSelection ? SCI_COPYALLOWLINE : SCI_COPY); break;
    case CmdPaste: send(SCI_PASTE); break;
    case CmdCopyBinary: case CmdCutBinary: case CmdPasteBinary: {
        std::string error;
        binaryEdit(command == CmdCopyBinary ? BinaryAction::Copy :
            command == CmdCutBinary ? BinaryAction::Cut : BinaryAction::Paste,
            [&](unsigned m,uintptr_t w,intptr_t l) { return send(m,w,l); },
            [&](std::string &bytes,uint64_t budget,std::string &e) { return host_.readBinaryClipboard(bytes,budget,e); },
            [&](const std::string &bytes,std::string &e) { return host_.writeBinaryClipboard(bytes,e); },
            ResourceLimits::mib(settings_.resources.selectionTextMiB),error);
        if (!error.empty()) host_.alert(error);
        break;
    }
    case CmdDelete: send(SCI_CLEAR); break;
    case CmdSelectAll: send(SCI_SELECTALL); break;
    case CmdFind:
    case CmdReplace: {
        auto seed = nativeFindDialogSeed(find_,settings_,
            [this](unsigned m,uintptr_t w,intptr_t l) { return send(m,w,l); });
        if (!host_.showFindDialog(seed, command == CmdReplace, [this](const FindRequest &request) { performFind(request); })) {
            const auto request = host_.promptFind(seed, command == CmdReplace);
            if (!request.cancelled) performFind(request);
        }
        break;
    }
    case CmdFindNext: findAgain(!find_.backwards); break;
    case CmdFindPrev: findAgain(find_.backwards); break;
    case CmdSetFindNext: case CmdSetFindPrevious:
    case CmdVolatileFindNext: case CmdVolatileFindPrevious:
        findSelection(command == CmdSetFindPrevious || command == CmdVolatileFindPrevious,
            command == CmdVolatileFindNext || command == CmdVolatileFindPrevious); break;
    case CmdFindCharacterRange: findCharacterRange(host_.promptCharacterRange({})); break;
    case CmdGoto: {
        const auto current = static_cast<uint64_t>(send(SCI_GETCURRENTPOS));
        const auto length = static_cast<uint64_t>(send(SCI_GETLENGTH));
        const auto line = static_cast<uint64_t>(send(SCI_LINEFROMPOSITION,current))+1;
        const auto chosen = host_.promptGotoPosition(line,send(SCI_GETLINECOUNT),current,length);
        if (chosen.cancelled) break;
        if (!chosen.offset) { gotoLine(chosen.position,chosen.column); break; }
        uint64_t target = 0; std::string error;
        const auto read = [this](uint64_t begin,size_t count,std::string &bytes,std::string &error) {
            const auto *data = reinterpret_cast<const char *>(send(SCI_GETRANGEPOINTER,begin,count));
            if (!data) { error = "无法读取跳转位置。"; return false; }
            bytes.assign(data,count); return true;
        };
        if (!normalizeGoToOffset(read,length,chosen.position,target,error)) { host_.alert(error); break; }
        send(SCI_ENSUREVISIBLE,send(SCI_LINEFROMPOSITION,target));
        gotoPosition(target); updateStatus();
        break;
    }
    case CmdWrap:
        wrap_ = !wrap_;
        for (const Doc &doc : docs_) applyView(doc.id);
        updateStatus();
        break;
    case CmdLineNumbers:
        lineNumbers_ = !lineNumbers_;
        for (const Doc &doc : docs_) applyView(doc.id);
        break;
    case CmdWhitespace: {
        auto candidate = settings(); candidate.whitespace = !whitespace_;
        setSettings(candidate); break;
    }
    case CmdEol: {
        auto candidate = settings(); candidate.eolVisible = !eolVisible_;
        setSettings(candidate); break;
    }
    case CmdZoomIn:
        send(SCI_ZOOMIN);
        zoom_ = static_cast<int>(send(SCI_GETZOOM));
        break;
    case CmdZoomOut:
        send(SCI_ZOOMOUT);
        zoom_ = static_cast<int>(send(SCI_GETZOOM));
        break;
    case CmdZoomReset:
        send(SCI_SETZOOM,0);
        zoom_ = 0;
        break;
    }
}

void App::onNotify(int docId, const SCNotification *notification) {
    Doc *doc = findDoc(docId);
    if (!doc || !notification) {
        return;
    }
    const bool current = active() && active()->id == docId;
    switch (notification->nmhdr.code) {
    case SCN_DOUBLECLICK:
        if (current && notification->modifiers == SCMOD_CTRL && !selectingDelimiter_) {
            const auto click = notification->position < 0 ? sendTo(docId,SCI_GETCURRENTPOS) : notification->position;
            const auto revision = doc->revision;
            const auto length = sendTo(docId,SCI_GETLENGTH);
            const auto left = settings_.leftDelimiter,right = settings_.rightDelimiter;
            const bool entire = settings_.delimiterEntireDocument;
            struct Guard {
                bool &busy; Host &host;
                Guard(bool &value,Host &h) : busy(value),host(h) { busy = true; }
                ~Guard() { host.selectionProgress(0,true); busy = false; }
            } guard(selectingDelimiter_,host_);
            const auto valid = [&] {
                const auto *live = findDoc(docId);
                return live && active() && active()->id == docId && live->revision == revision &&
                    sendTo(docId,SCI_GETLENGTH) == length;
            };
            uint64_t ticks = 0;
            try {
                EditorTextCursor text([&](unsigned m,uintptr_t w,intptr_t l) { return sendTo(docId,m,w,l); },
                    static_cast<uint64_t>(length),[&] {
                        if (!valid() || !host_.selectionProgress(++ticks*1024,false)) return false;
                        return valid();
                    });
                const auto selected = selectDelimitedText(text,static_cast<uint64_t>(click),left,right,entire);
                if (selected.found && valid()) {
                    sendTo(docId,SCI_SETCURRENTPOS,selected.caret);
                    sendTo(docId,SCI_SETANCHOR,selected.anchor);
                }
            } catch (const std::exception &e) { host_.findFeedback(e.what()); }
            break;
        }
        if (current && !notification->modifiers && settings_.urlStyle &&
            sendTo(docId,SCI_INDICATORVALUEAT,UrlIndicator,notification->position)) {
            const auto a = sendTo(docId,SCI_INDICATORSTART,UrlIndicator,notification->position);
            const auto b = sendTo(docId,SCI_INDICATOREND,UrlIndicator,notification->position);
            std::string text(size_t(b-a)+1,0),error;
            Sci_TextRangeFull range{{a,b},text.data()};
            sendTo(docId,SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); text.resize(size_t(b-a));
            sendTo(docId,SCI_SETSEL,notification->position,notification->position);
            if (!host_.openWebAddress(text,{},error)) host_.alert(error);
        }
        break;
    case SCN_CALLTIPCLICK:
        if (current && notification->position) cycleCallTip(notification->position == 1 ? -1 : 1);
        break;
    case SCN_MACRORECORD: recordMacro(docId, *notification); break;
    case SCN_CHARADDED:
        if (current && !playingMacro_ && !restoring_ && !recordingDoc_) {
            const auto info = documents();
            const auto item = std::find_if(info.begin(),info.end(),[&](const auto &d) { return d.id == docId; });
            std::string error;
            maintainAutomaticIndent([&](unsigned m,uintptr_t w,intptr_t l) { return sendTo(docId,m,w,l); },
                notification->ch,doc->syntaxLanguage,settings_,error);
            if (item != info.end()) insertAutomaticInput([&](unsigned m,uintptr_t w,intptr_t l) { return sendTo(docId,m,w,l); },
                notification->ch,item->language,settings_.completion,settings_.resources,doc->automaticInput,error);
            if (!error.empty()) host_.findFeedback(error);
            ApiDefinitions definitions;
            std::string api;
            if (!apiForLanguage(doc->syntaxLanguage,api,error)) {
                host_.findFeedback(error); break;
            }
            parseApiDefinitions(api,definitions,error,settings_.resources);
            if (notification->ch == definitions.start || notification->ch == definitions.separator ||
                notification->ch == definitions.stop || notification->ch == definitions.terminal || send(SCI_CALLTIPACTIVE)) showCallTip(true);
            else completeWord(true);
        }
        break;
    case SCN_MODIFIED:
        if (!doc->transient && (notification->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT))) {
            doc->automaticInput.modified(notification->position,notification->length,notification->modificationType);
            ++doc->revision;
            if (!editingSearch_ && scopeDoc_ == docId) scopeDoc_ = 0;
            if (!navigatingResult_) {
                searchHits_.clear(); searchHitIndex_ = -1; host_.invalidateSearchResults();
            }
            lastZeroMatch_ = -1;
            sendTo(docId, SCI_SETINDICATORCURRENT, 8);
            sendTo(docId, SCI_INDICATORCLEARRANGE, 0, sendTo(docId, SCI_GETLENGTH));
        }
        break;
    case SCN_SAVEPOINTLEFT:
        doc->modified = true;
        if (current) touchTitles();
        break;
    case SCN_SAVEPOINTREACHED:
        doc->modified = doc->diskChanged || doc->encoding != doc->savedEncoding;
        if (current) touchTitles();
        break;
    case SCN_MARGINCLICK:
        if (current) {
            const auto line = send(SCI_LINEFROMPOSITION, notification->position);
            if (notification->margin == 1) send((send(SCI_MARKERGET, line) & 1) ? SCI_MARKERDELETE : SCI_MARKERADD, line, 0);
            else if (notification->margin == 3) send(SCI_TOGGLEFOLD, line);
        }
        break;
    case SCN_UPDATEUI:
        if (current && !decorating_) refreshDecorations(
            [this,docId](unsigned m,uintptr_t w,intptr_t l) { return sendTo(docId,m,w,l); },docId);
        if (current) {
            host_.updateLineNumberMargins(docId,lineNumbers_,settings_.lineNumberDynamicWidth);
            const intptr_t pos = sendTo(docId, SCI_GETCURRENTPOS);
            intptr_t bracePos = pos;
            intptr_t match = pos > 0 ? sendTo(docId, SCI_BRACEMATCH, static_cast<uintptr_t>(pos - 1), 0) : -1;
            if (match >= 0) {
                bracePos = pos - 1;
            } else {
                match = sendTo(docId, SCI_BRACEMATCH, static_cast<uintptr_t>(pos), 0);
            }
            if (match >= 0) {
                sendTo(docId, SCI_BRACEHIGHLIGHT, static_cast<uintptr_t>(bracePos), match);
            } else {
                sendTo(docId, SCI_BRACEBADLIGHT, static_cast<uintptr_t>(-1));
            }
            updateStatus();
            if (sendTo(docId,SCI_CALLTIPACTIVE) && !playingMacro_ && !restoring_) showCallTip(true);
        }
        break;
    default:
        break;
    }
}

void App::onTabChanged(int doc) {
    if (!doc) { moveMacroRecording(0); active_ = -1; return; }
    for (int i = 0; i < static_cast<int>(docs_.size()); ++i) {
        if (docs_[static_cast<size_t>(i)].id == doc) {
            moveMacroRecording(doc);
            active_ = i;
            const bool reload = docs_[static_cast<size_t>(i)].deferredReload;
            docs_[static_cast<size_t>(i)].deferredReload = false;
            host_.showEditor(doc);
            if (reload) {
                if (reloadDocument(*findDoc(doc),{},true)) {
                    if (settings_.fileReloadGoEnd) host_.externalReloadToEnd(doc,true);
                } else if (auto *remaining = findDoc(doc)) {
                    remaining->diskChanged = true; remaining->modified = true;
                }
            }
            touchTitles();
            return;
        }
    }
}

void App::onTabOrderChanged(const std::vector<int> &ids) {
    if(ids.size()!=docs_.size()) return;
    const int selected=active()?active()->id:0;
    std::vector<Doc> ordered;
    for(int id:ids) {
        const auto *doc=findDoc(id);
        if(!doc||std::any_of(ordered.begin(),ordered.end(),[id](const Doc &d){return d.id==id;})) return;
        ordered.push_back(*doc);
    }
    docs_=std::move(ordered);
    for(size_t i=0;i<docs_.size();++i) if(docs_[i].id==selected) active_=static_cast<int>(i);
    touchTitles();
}

bool App::onCloseRequested() {
    const int previous = active_ ;
    for (Doc &doc : docs_) {
        if (!doc.modified) continue;
        active_ = static_cast<int>(&doc - docs_.data());
        host_.showEditor(doc.id);
        if (!confirmClose(doc)) {
            touchTitles(); return false;
        }
    }
    active_ = previous;
    if (active()) host_.showEditor(active()->id);
    persistCleanState();
    return true;
}

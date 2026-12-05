#include <cstddef>
#include <cstdlib>
#include <cstdint>
#include <cassert>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <map>
#include <set>
#include <forward_list>
#include <optional>
#include <algorithm>
#include <iterator>
#include <memory>
#include <chrono>
#include <atomic>
#include <mutex>
#include <thread>
#include <future>
#include "ScintillaTypes.h"
#include "ScintillaMessages.h"
#include "ScintillaStructures.h"
#include "NotepadSharpExtensions.h"
#include "ILoader.h"
#include "ILexer.h"
#include "Debugging.h"
#include "Geometry.h"
#include "Platform.h"
#include "CharacterType.h"
#include "CharacterCategoryMap.h"
#include "Position.h"
#include "UniqueString.h"
#include "SplitVector.h"
#include "Partitioning.h"
#include "RunStyles.h"
#include "ContractionState.h"
#include "CellBuffer.h"
#include "PerLine.h"
#include "KeyMap.h"
#include "Indicator.h"
#include "LineMarker.h"
#include "Style.h"
#include "ViewStyle.h"
#include "CharClassify.h"
#include "Decoration.h"
#include "CaseFolder.h"
#include "Document.h"
#include "UniConversion.h"
#include "DBCS.h"
#include "Selection.h"
#include "PositionCache.h"
#include "EditModel.h"
#include "MarginView.h"
#include "EditView.h"
#include "HostLayout.h"
using namespace Scintilla;
using namespace Scintilla::Internal;
namespace {
class HostModel final : public EditModel {
public:
    Sci::Line TopLineOfMain() const noexcept override { return 0; }
    Point GetVisibleOriginInMain() const override { return Point(); }
    Sci::Line LinesOnScreen() const override { return 1; }
};
class HostLayout final : public NSNativeLayout {
    HostModel model_;
    ViewStyle style_;
    EditView view_;
    std::unique_ptr<Surface> surface_;
    int width_;
    bool unicodeEnds_;
    std::map<uint64_t,std::vector<int>> tabs_;
    std::optional<std::pair<std::string,std::string>> emptyLineKey_;
    NSLineLayout emptyLineLayout_;
public:
    HostLayout(const EditModel &model,const ViewStyle &style,const EditView &view,Surface &surface,int width,uint64_t lineOffset) :
        style_(style),width_(width),unicodeEnds_(model.pdoc->GetLineEndTypesActive() != LineEndType::Default) {
        // ViewStyle copies leave realised metrics at defaults for printing.
        // Screen measurement retains the actual view's metrics.
        style_.technology = style.technology;
        style_.lineHeight = style.lineHeight; style_.lineOverlap = style.lineOverlap;
        style_.maxAscent = style.maxAscent; style_.maxDescent = style.maxDescent;
        style_.aveCharWidth = style.aveCharWidth; style_.spaceWidth = style.spaceWidth; style_.tabWidth = style.tabWidth;
        style_.someStylesForceCase = style.someStylesForceCase;
        style_.someStylesProtected = style.someStylesProtected;
        // Platform fonts may own mutable draw attributes (CoreText colours).
        // Allocate worker-owned fonts using the captured device height.
        std::map<FontSpecification,std::shared_ptr<Font>> fonts;
        for (auto &s : style_.styles) {
            auto &font = fonts[static_cast<const FontSpecification &>(s)];
            if (!font) {
                const float height = static_cast<float>(surface.DeviceHeightFont(s.sizeZoomed))/FontSizeMultiplier;
                font = Font::Allocate(FontParameters(s.fontName,height,s.weight,s.italic,s.extraFontFlag,
                    style_.technology,s.characterSet,style_.localeName.c_str(),s.stretch));
            }
            s.font = font;
        }
        model_.pdoc->SetDBCSCodePage(model.pdoc->dbcsCodePage);
        model_.pdoc->SetHostLineEndTypes(model.pdoc->GetLineEndTypesActive());
        model_.pdoc->SetUndoCollection(false);
        model_.pdoc->tabInChars = model.pdoc->tabInChars;
        model_.pdoc->indentInChars = model.pdoc->indentInChars;
        model_.pdoc->actualIndentInChars = model.pdoc->actualIndentInChars;
        model_.bidirectional = model.bidirectional;
        surface_ = surface.CreateMeasurementSurface(style_.technology);
        surface_->SetMode(model_.CurrentSurfaceMode());
        *model_.reprs = *model.reprs;
        view_.tabWidthMinimumPixels = view.tabWidthMinimumPixels;
        view_.SetLayoutThreads(view.GetLayoutThreads());
        if (view.ldTabstops) for (Sci::Line line = 0;line < model.pdoc->LinesTotal();++line)
            for (int x = view.GetNextTabstop(line,0);x > 0;x = view.GetNextTabstop(line,x))
                tabs_[lineOffset+line].push_back(x);
    }
    bool unicodeLineEnds() const override { return unicodeEnds_; }
    NSLineLayout measure(std::string_view text,std::string_view styles,uint64_t line) override {
        if (text.size() > INT32_MAX-1 || (!styles.empty() && styles.size() != text.size()))
            throw std::runtime_error("屏幕排版单行长度或样式无效。");
        const bool emptyLine = text.empty() || text == "\r" || text == "\n" || text == "\r\n" ||
            (unicodeEnds_ && (text == "\xc2\x85" || text == "\xe2\x80\xa8" || text == "\xe2\x80\xa9"));
        std::pair<std::string,std::string> emptyKey;
        if (emptyLine) {
            emptyKey = {std::string(text),std::string(styles)};
            if (emptyLineKey_ && *emptyLineKey_ == emptyKey) return emptyLineLayout_;
        }
        model_.pdoc->DeleteChars(0,model_.pdoc->Length());
        model_.pdoc->InsertString(0,text);
        if (!styles.empty()) {
            model_.pdoc->StartStyling(0);
            model_.pdoc->SetStyles(styles.size(),styles.data());
        }
        view_.ClearAllTabstops();
        if (const auto found = tabs_.find(line);found != tabs_.end())
            for (int x : found->second) view_.AddTabstop(0,x);
        view_.llc.Deallocate();
        const auto layout = view_.RetrieveLineLayout(0,model_);
        view_.LayoutLine(model_,surface_.get(),style_,layout.get(),width_);
        NSLineLayout result;
        result.characters = layout->numCharsInLine;
        result.beforeEol = layout->numCharsBeforeEOL;
        result.indent = layout->wrapIndent;
        for (int row = 0;row < layout->lines;++row) result.starts.push_back(layout->LineStart(row));
        result.positions.assign(layout->positions.get(),layout->positions.get()+layout->numCharsInLine+1);
        if (emptyLine) { emptyLineKey_ = std::move(emptyKey); emptyLineLayout_ = result; }
        return result;
    }
};
}
NSNativeLayoutPtr Scintilla::Internal::CaptureHostLayout(const EditModel &model,const ViewStyle &style,const EditView &view,Surface &surface,int width,uint64_t lineOffset) {
    return std::make_shared<HostLayout>(model,style,view,surface,width,lineOffset);
}
uint64_t Scintilla::Internal::HostLayoutFingerprint(const EditModel &model,const ViewStyle &style,const EditView &view,uint64_t lineOffset) {
    uint64_t result = model.reprs->Fingerprint();
    const auto add = [&](auto value) {
        using T = decltype(value);
        result ^= std::hash<T>{}(value)+0x9e3779b97f4a7c15ULL+(result<<6)+(result>>2);
    };
    add(model.pdoc->tabInChars); add(model.pdoc->actualIndentInChars);
    add(static_cast<int>(model.pdoc->GetLineEndTypesActive()));
    add(view.tabWidthMinimumPixels); add(static_cast<int>(style.technology));
    add(style.ctrlCharPadding); add(style.controlCharWidth); add(style.lastSegItalicsOffset);
    add(style.zoomLevel); add(style.viewEOL); add(style.tabWidth); add(style.spaceWidth); add(style.aveCharWidth);
    add(static_cast<int>(style.wrap.state)); add(static_cast<int>(style.wrap.indentMode));
    add(static_cast<int>(style.wrap.visualFlags)); add(style.wrap.visualStartIndent);
    add(style.localeName);
    for (const auto &s : style.styles) {
        add(std::string_view(s.fontName ? s.fontName : ""));
        add(s.size); add(s.sizeZoomed); add(static_cast<int>(s.weight)); add(static_cast<int>(s.stretch));
        add(s.italic); add(static_cast<int>(s.characterSet)); add(static_cast<int>(s.extraFontFlag));
        add(s.visible); add(static_cast<int>(s.caseForce)); add(std::string_view(s.invisibleRepresentation));
        add(s.spaceWidth); add(s.aveCharWidth); add(s.monospaceASCII); add(s.checkMonospaced);
    }
    if (view.ldTabstops) for (Sci::Line line = 0;line < model.pdoc->LinesTotal();++line)
            for (int x = view.GetNextTabstop(line,0);x > 0;x = view.GetNextTabstop(line,x)) { add(lineOffset+line); add(x); }
    return result;
}

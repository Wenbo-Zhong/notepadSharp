#pragma once
#include "NppCommands.h"
#include "NppPreferences.h"
#include <wx/modalhook.h>
#include "MainFrame.h"
#include "WxStrings.h"
#include "VerticalTabs.h"
#include "ProjectTreePanel.h"
#include "WindowManagerDialog.h"
#include "NativeDroppedFiles.h"
#include "IncrementalFindBar.h"
#include "UtilityPanels.h"
#include "MacroRunnerDialog.h"
#include "FindInResultsDialog.h"
#include "RunDialog.h"
#include "WorkflowFiles.h"
#include "RecentFilesMenu.h"
#include "FileOperations.h"
#include <wx/dcmemory.h>
#include <wx/clipbrd.h>
#include <wx/fileconf.h>
#include <wx/splitter.h>

using notepadsharp::wxui::MainFrame;
using notepadsharp::wxui::U;
using notepadsharp::wxui::W;

#ifdef __WXOSX_COCOA__
bool nativeEditorDropFiles(NativeEditor *editor,const std::vector<std::string> &paths);
void nativeEditorMiddle(NativeEditor *editor,bool down);
#endif

inline void runTabPaletteTests() {
    EditorSettings settings;
    require(TabColours::resolve(TabColours::palette(0),settings) == 0xf3f0cb &&
        TabColours::resolve(TabColours::palette(2),settings) == 0xcbdbf3 &&
        TabColours::resolve(TabColours::palette(2),settings,true) == 0x4585e4,
        "original XML palette and saturated active colour use integer Windows HLS");
    LanguageStyle tab{"*",0,-1,0x0000ff}; tab.name = "Tab color 3";
    settings.styles = {tab};
    require(TabColours::resolve(TabColours::palette(2),settings) == 0xff0000 &&
        TabColours::resolve(TabColours::palette(0),settings) == 0xf3f0cb,
        "custom palette BGR storage converts to RGB without changing unrelated slots");
    settings = EditorSettings{};
    settings.tabPinButton = true;
    wxFrame window(nullptr,wxID_ANY,"Tab palette");
    TabColourState state{TabColours::palette(2),true};
    PreferenceTabArt art(settings,[](wxWindow *) { return true; },[&](wxWindow *) { return state; });
    const auto canvas = window.FromDIP(wxSize(240,80));
    wxBitmap bitmap(canvas.x,canvas.y,32); wxMemoryDC dc(bitmap);
    wxAuiNotebookPage page; page.caption = "Palette"; page.window = &window;
    const auto pixel = [&](int x,int y) {
        dc.SelectObject(wxNullBitmap);
        const auto image = bitmap.ConvertToImage(); dc.SelectObject(bitmap);
        require(image.IsOk(),"read tab drawing bitmap");
        return (image.GetRed(x,y)<<16)|(image.GetGreen(x,y)<<8)|image.GetBlue(x,y);
    };
    art.DrawPageTab(dc,&window,page,wxRect(wxPoint(),canvas));
    require(pixel(window.FromDIP(4),page.rect.height/2) == 0xcbdbf3,"inactive horizontal tab fills complete original colour background");
    require(std::any_of(page.buttons.begin(),page.buttons.end(),[](const auto &button) {
        return button.id == wxAUI_BUTTON_PIN && !button.rect.IsEmpty() && (button.curState&wxAUI_BUTTON_STATE_CHECKED);
    }),"pinned horizontal tab draws checked pin at an actionable rectangle");
    page.active = true; art.DrawPageTab(dc,&window,page,wxRect(wxPoint(),canvas));
    require(pixel(window.FromDIP(12),page.rect.height-window.FromDIP(3)) == 0x4585e4,
        "active focused horizontal tab retains saturated custom colour in its bottom indicator");
    state.focused = false; art.DrawPageTab(dc,&window,page,wxRect(wxPoint(),canvas));
    require(pixel(window.FromDIP(12),page.rect.height-window.FromDIP(3)) == 0xcbdbf3,
        "active other-view tab retains unsaturated custom colour in its bottom indicator");
    dc.SelectObject(wxNullBitmap);
}

inline void runWindowTabParityTests(const std::filesystem::path &temp) {
    std::fprintf(stderr,"[main-tabs] window parity start\n");
    const auto root = temp/"window-parity";
    std::filesystem::create_directories(root);
    runTabPaletteTests();
    {
    MainFrame frame((root/"state").u8string()); frame.Show();
    std::string error;
    for (const auto &name : {"file10.txt","file2.txt","file02.txt"})
        require(writeFileAtomic((root/name).u8string(),name,error),"write natural tab order fixtures");
    std::vector<int> ids;
    for (const auto &name : {"file10.txt","file2.txt","file02.txt"}) {
        frame.OpenInput((root/name).u8string()); ids.push_back(frame.SelectedId());
    }
    auto *book = frame.tabs_;
    frame.SelectDocument(ids[0]);
    {
        const int id = ids[1];
        const auto file = W(frame.app_.documentPath(id));
        require(!frame.app_.settings().docPeekOnTab && !frame.app_.settings().docPeekOnMap && file.EndsWith("file2.txt") &&
            frame.TabToolTip(id,"file2.txt") == file,"tab preview is off by default and preserves the path");
        SettingsDialog dialog(&frame,frame.app_.settings(),{});
        auto *peek = dynamic_cast<wxCheckBox *>(dialog.FindWindowByName("doc_peek_on_tab",&dialog));
        auto *mapPeek = dynamic_cast<wxCheckBox *>(dialog.FindWindowByName("doc_peek_on_map",&dialog));
        require(peek && !peek->GetValue() && mapPeek && !mapPeek->GetValue(),"separate tab and map preview checkboxes");
        pugi::xml_document xml; EditorSettings imported,loaded; NppImportReport report;
        const auto prefs = (root/"map-preview.settings").u8string();
        require(xml.load_string(R"(<GUIConfigs><GUIConfig name="MISC" docPeekOnTab="no" docPeekOnMap="yes"/></GUIConfigs>)") &&
            readNppPreferences(xml.child("GUIConfigs"),imported,report,error) && report.omitted.empty() &&
            saveSettings(prefs,imported) && loadSettings(prefs,loaded) && !loaded.docPeekOnTab && loaded.docPeekOnMap,
            "map preview imports and persists independently of text preview");
        mapPeek->SetValue(true);
        auto settings = frame.app_.settings(); settings.docPeekOnMap = dialog.result().docPeekOnMap;
        require(settings.docPeekOnMap && frame.app_.setSettings(settings),"enable map preview only");
        auto *owner = frame.Views(ids[0]);
        auto *map = owner->documentMap();
        auto *editor = frame.Views(id)->primary();
        owner->setMap(false); frame.PreviewTabMap(id);
        require(!owner->mapShown() && map->GetDocPointer() == owner->primary()->GetDocPointer(),
            "hover never opens a hidden map");
        owner->setMap(true); frame.PreviewTabMap(id);
        require(map->GetDocPointer() == editor->GetDocPointer() && frame.TabToolTip(id,"file2.txt") == file,
            "map-only preview keeps the path tooltip");
        frame.PreviewTabMap(ids[0]);
        require(map->GetDocPointer() == owner->primary()->GetDocPointer(),"hovering the active tab restores the map");
        peek->SetValue(true);
        settings.docPeekOnTab = dialog.result().docPeekOnTab;
        require(settings.docPeekOnTab && frame.app_.setSettings(settings),"enable tab preview");
        owner->setMap(true);
        wxTheApp->Yield(true); frame.Layout();
        auto *control = book->GetActiveTabCtrl();
        require(control != nullptr,"active group has a native tab strip");
        control->Refresh(); control->Update();
        const int index = control->GetIdxFromWindow(frame.PageInGroup(id,book));
        require(index != wxNOT_FOUND,"inactive document has a native tab");
        const auto rect = control->GetPage(index).rect;
        const wxPoint point(rect.x+rect.width/2,rect.y+rect.height/2);
        const std::string draft = "\r\n\t中文😀\rthird\nfourth\nfifth\nsixth\nseventh\n"+std::string(2010,'a')+"😀\nhidden";
        editor->send(SCI_APPENDTEXT,draft.size(),reinterpret_cast<intptr_t>(draft.data()));
        editor->send(SCI_SETSEL,1,4);
        owner->primary()->send(SCI_SETSEL,2,5);
        map->SetSelection(1,3);
        const auto colour = map->send(SCI_STYLEGETFORE,0);
        auto *sourceMap = frame.Views(id)->documentMap();
        const auto oldColour = sourceMap->send(SCI_STYLEGETFORE,0);
        sourceMap->send(SCI_STYLESETFORE,0,colour ^ 0xffffff);
        auto *focus = wxWindow::FindFocus();
        wxMouseEvent hover(wxEVT_MOTION); hover.SetPosition(point); hover.SetEventObject(control);
        control->GetEventHandler()->ProcessEvent(hover);
        const auto tip = control->GetToolTipText();
        require(tip.StartsWith(file+"\n\nfile2.txt\n    中文😀\nthird") && tip.Contains("…") &&
            !tip.Contains("hidden") && tip.size() < file.size()+200,
            "native hover previews the bounded in-memory UTF-8 draft with normalized line endings");
        require(map->GetDocPointer() == editor->GetDocPointer() && map->GetLength() == editor->GetLength() &&
            map->send(SCI_STYLEGETFORE,0) == (colour ^ 0xffffff) &&
            owner->primary()->send(SCI_GETANCHOR) == 2 && owner->primary()->send(SCI_GETCURRENTPOS) == 5,
            "native hover shows live source and its syntax colours without changing the owner selection");
        require(frame.SelectedId() == ids[0] && frame.app_.activeDocument() == ids[0] &&
            wxWindow::FindFocus() == focus && editor->send(SCI_GETANCHOR) == 1 && editor->send(SCI_GETCURRENTPOS) == 4 &&
            frame.TabToolTip(ids[0],"file10.txt") == W(frame.app_.documentPath(ids[0])),
            "hover preserves focus, selection and document identity and skips the visible document");
        wxMouseEvent leave(wxEVT_LEAVE_WINDOW); leave.SetEventObject(control);
        control->GetEventHandler()->ProcessEvent(leave);
        require(!control->GetToolTip(),"leaving the native tab strip clears the preview");
        require(map->GetDocPointer() == owner->primary()->GetDocPointer() &&
            map->send(SCI_STYLEGETFORE,0) == colour && map->send(SCI_GETANCHOR) == 1 && map->send(SCI_GETCURRENTPOS) == 3,
            "leaving the tab restores map document, colours and range");
        sourceMap->send(SCI_STYLESETFORE,0,oldColour);
        owner->setMap(false);
        editor->send(SCI_UNDO);
        require(!editor->send(SCI_GETMODIFY) && frame.TabToolTip(id,"file2.txt") == file+"\n\nfile2.txt",
            "next hover reflects undo without reading the file from disk");
    }
    frame.windowCommand(CmdWindowNameAsc);
    require(frame.GroupOrder(book) == std::vector<int>({ids[2],ids[1],ids[0]}) &&
        frame.SelectedId() == ids[0],"original natural window sort applies to visible tabs and keeps selected document");
    frame.windowCommand(CmdTab1);
    require(frame.SelectedId() == ids[2],"numbered tab command uses sorted visible order");
    frame.windowCommand(CmdTab9);
    require(frame.SelectedId() == ids[0],"absent numbered tab selects last original tab");
    frame.windowCommand(CmdFirstTab);
    frame.windowCommand(CmdTabBackward);
    require(frame.GroupOrder(book).front() == ids[2],"move-backward stops at first tab");
    frame.windowCommand(CmdTabForward);
    require(frame.GroupOrder(book) == std::vector<int>({ids[1],ids[2],ids[0]}) &&
        frame.SelectedId() == ids[2],"moving tab changes visible order and retains selection");
    frame.windowCommand(CmdLastTab);
    frame.windowCommand(CmdTabForward);
    require(frame.GroupOrder(book).back() == ids[0],"move-forward stops at last tab");
    frame.SelectDocument(ids[1]); frame.SelectDocument(ids[2]);
    frame.ShowDocumentSwitcher(false);
    require(frame.switcher_ && frame.switcher_->selection().id == ids[1] &&
        frame.SelectedId() == ids[2],"Ctrl+Tab stages most recent document without premature activation");
    frame.switcher_->cancel(); wxTheApp->ProcessPendingEvents();
    require(frame.SelectedId() == ids[2],"Escape cancels document switch without modifying MRU");
    frame.ShowDocumentSwitcher(false); frame.switcher_->commit(); wxTheApp->ProcessPendingEvents();
    require(frame.SelectedId() == ids[1],"document switcher commits chosen MRU document");
    frame.SelectDocument(ids[2]); frame.TransferView(true);
    auto *secondary = frame.tabs_;
    require(secondary != book && frame.GroupOrder(secondary).size() == 1,"clone is a separate switcher view entry");
    wxCommandEvent next(wxEVT_MENU,CmdNextTab); frame.GetEventHandler()->ProcessEvent(next);
    require(frame.tabs_ == secondary && frame.SelectedId() == ids[2],"next tab wraps inside active group");
    frame.windowCommand(CmdTab9);
    require(frame.tabs_ == secondary && frame.SelectedId() == ids[2],"numbered tab stays in current cloned group");
    auto settings = frame.app_.settings(); settings.documentSwitcher = false; settings.switcherMru = false;
    frame.app_.setSettings(settings); frame.ShowDocumentSwitcher(false);
    require(frame.tabs_ == book && frame.SelectedId() == ids[1],"disabled popup directly cycles both views in visible order");
    require(nppCommandId(44094) == CmdTab9 && nppCommandId(44116) == CmdFirstTab &&
        nppCommandId(44098) == CmdTabForward && nppCommandId(11011) == CmdWindowDateDesc,
        "original numbered move and window sort IDs route to real actions");
    EditorSettings restored;
    require(saveSettings((root/"switcher.settings").u8string(),settings) &&
        loadSettings((root/"switcher.settings").u8string(),restored) && !restored.documentSwitcher && !restored.switcherMru,
        "document switcher preferences survive settings round trip");
    settings.switcherMru = true; frame.app_.setSettings(settings);
    frame.SelectDocument(ids[0]); frame.SelectDocument(ids[2]);
    frame.CloseTabs({ids[2]},0,book);
    require(frame.tabs_ == book && frame.SelectedId() == ids[0],
        "closing a cloned tab restores most recent remaining document in that same view");
    frame.app_.onCommand(static_cast<Command>(nppCommandId(11020)));
    require(frame.SelectedId() == ids[1],"original window index command resolves current visible group order");
    std::string encoded;
    const std::string decoded = "中😀\r\nend";
    std::fprintf(stderr,"[main-tabs] encoded window size\n");
    require(TextEncoding::encode(decoded,"UTF-16 LE",encoded,error) &&
        writeFileAtomic((root/"utf16.txt").u8string(),encoded,error),"write encoded window length fixture");
    auto *disk = frame.OpenDiskEditor((root/"utf16.txt").u8string(),false); awaitDiskEditorFrame(*disk);
    const auto diskId = frame.IdOf(disk);
    const auto sizeOf = [&](const auto &rows,int id) {
        const auto row = std::find_if(rows.begin(),rows.end(),[id](const auto &r) { return r.id == id; });
        require(row != rows.end(),"window metadata includes paged document"); return row->size;
    };
    require(sizeOf(frame.WindowDocuments(frame.tabs_,true),diskId) == decoded.size(),
        "window size uses decoded UTF8 bytes rather than UTF16 source bytes or BOM");
    disk->editor()->send(SCI_GOTOPOS,0); disk->editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("草稿"));
    require(sizeOf(frame.WindowDocuments(frame.tabs_,true),diskId) == decoded.size()+std::string("草稿").size(),
        "window size includes current bounded draft without loading complete GUI text");
    require(disk->windowLanguage() == "normal","plain text window type uses original language identity");
    disk->dispatchCommand(CmdUndo); awaitDiskEditorFrame(*disk);
    const auto invoke = [&](Command command) {
        wxCommandEvent event(wxEVT_MENU,command); frame.GetEventHandler()->ProcessEvent(event); wxTheApp->ProcessPendingEvents();
    };
    invoke(CmdTabColor5);
    require(disk->tabColor() == TabColours::palette(4) && frame.tabDecorations_[diskId].second == TabColours::palette(4),
        "original fixed colour command updates paged tab model and visible decoration");
    invoke(CmdTabMoveFirst);
    require(frame.GroupOrder(frame.tabs_).front() == diskId,"paged tab moves to first using original command");
    invoke(CmdTabMoveLast);
    require(frame.GroupOrder(frame.tabs_).back() == diskId,"paged tab moves to last using original command");
    invoke(CmdTabColorNone); require(disk->tabColor() == -1,"paged remove colour clears persisted colour");
    frame.SelectDocument(ids[0]); invoke(CmdTabColor1);
    require(frame.tabDecorations_[ids[0]].second == TabColours::palette(0),"ordinary fixed colour command retains palette identity");
    settings = frame.app_.settings(); settings.tabVertical = true; settings.tabCompactLength = 5;
    settings.tabPinButton = true; settings.tabReduced = true; settings.tabInactiveButtons = false;
    require(frame.app_.setSettings(settings),"apply vertical tab preferences");
    wxTheApp->Yield(true); frame.Layout(); frame.RefreshVerticalTabs();
    auto *strip = frame.verticalTabs_[0];
    require(compactTabCaption("filename.txt",5) == "fi..." && compactTabCaption("filename.txt",2) == ".." &&
        compactTabCaption("short",5) == "short","original filename compaction includes trailing dots in configured length");
    require(strip->IsShown() && book->GetTabCtrlHeight() == 0 &&
        strip->rows().size() == frame.GroupOrder(book).size() &&
        strip->rows()[0].title.length() > strip->rows()[0].label.length(),
        "true vertical strip replaces native horizontal tabs and preserves full tooltip titles");
    const int clickId = strip->rows().front().id;
    strip->ScrollToRow(0);
    const auto mouse = [&](wxEventType type,const wxPoint &point) {
        wxMouseEvent event(type); event.SetPosition(point); strip->GetEventHandler()->ProcessEvent(event);
    };
    const auto bodyPoint = [](const wxRect &rect) { return wxPoint(rect.x+rect.width/2,rect.GetBottom()-8); };
    {
        const auto row = std::find_if(strip->rows().begin(),strip->rows().end(),[&](const auto &r) { return r.id == ids[1]; });
        require(row != strip->rows().end(),"vertical strip contains inactive document");
        const auto index = size_t(row-strip->rows().begin());
        auto *owner = frame.Views(ids[0]); owner->setMap(true);
        auto *map = owner->documentMap();
        strip->ScrollToRow(index); mouse(wxEVT_MOTION,bodyPoint(strip->rowRect(index)));
        require(strip->GetToolTipText() == W(frame.app_.documentPath(ids[1]))+"\n\nfile2.txt" &&
            map->GetDocPointer() == frame.Views(ids[1])->primary()->GetDocPointer() &&
            frame.SelectedId() == ids[0] && frame.TabToolTip(diskId,"utf16.txt") == "utf16.txt",
            "vertical hover uses the same text and map previews");
        mouse(wxEVT_LEAVE_WINDOW,{}); strip->ScrollToRow(0);
        require(map->GetDocPointer() == owner->primary()->GetDocPointer(),"vertical leave restores the map");
        frame.PreviewTabMap(ids[1]); frame.PreviewTabMap(diskId);
        require(map->GetDocPointer() == owner->primary()->GetDocPointer(),"paged tabs skip the shared-document preview");
        owner->setMap(false);
    }
    mouse(wxEVT_LEFT_DOWN,bodyPoint(strip->rowRect(0)));
    mouse(wxEVT_LEFT_UP,bodyPoint(strip->rowRect(0)));
    require(frame.SelectedId() == clickId,"actual vertical row click activates ordinary or paged document");
    require(strip->rowRect(0).height > strip->rowRect(0).width && !strip->actionRect(0,true).IsEmpty(),
        "vertical label and button layout uses rotated narrow tabs");
    const auto pinRect = strip->actionRect(0,true);
    mouse(wxEVT_LEFT_DOWN,wxPoint(pinRect.x+pinRect.width/2,pinRect.y+pinRect.height/2));
    require(!frame.tabDecorations_[clickId].first,"vertical pin button waits for mouse release");
    mouse(wxEVT_LEFT_UP,bodyPoint(strip->rowRect(0)));
    require(!frame.tabDecorations_[clickId].first,"releasing outside button cancels pin action");
    mouse(wxEVT_LEFT_DOWN,wxPoint(pinRect.x+pinRect.width/2,pinRect.y+pinRect.height/2));
    mouse(wxEVT_LEFT_UP,wxPoint(pinRect.x+pinRect.width/2,pinRect.y+pinRect.height/2));
    require(frame.tabDecorations_[clickId].first && !strip->actionRect(0,false).IsEmpty(),
        "actual vertical pin button updates model while original close target remains available");
    const auto pinnedOrder = frame.GroupOrder(book); invoke(CmdTabMoveLast);
    require(frame.GroupOrder(book) == pinnedOrder,"moving pinned tab to end stops at its original group boundary");
    frame.CloneInto(clickId,frame.tabGroups_[1]); frame.UpdateSplit();
    auto *clone = frame.clones_.at(clickId);
    const auto &cloneRows = frame.verticalTabs_[1]->rows();
    const auto cloneRow = std::find_if(cloneRows.begin(),cloneRows.end(),[&](const auto &row) { return row.id == clickId; });
    require(frame.tabPins_->at(clone) && cloneRow != cloneRows.end() && cloneRow->pinned,
        "new clone immediately inherits pinned drawing state in both tab orientations");
    frame.RemoveClone(clickId); frame.UpdateSplit();
    require(!frame.tabPins_->count(clone) && !frame.tabColours_->count(clone),"closing clone removes its tab drawing state");
    frame.tabs_ = book; frame.SelectDocument(clickId);
    invoke(CmdPinTab);
    require(!frame.tabDecorations_[clickId].first,"vertical pin command can restore unpinned state");
    frame.togglePostIt();
    require(!strip->IsShown(),"sticky mode also hides rotated tab strip");
    frame.togglePostIt(); require(strip->IsShown(),"sticky restore restores rotated tab strip");
    frame.toggleDistractionFree(); require(!strip->IsShown(),"focus mode hides rotated tab strip");
    frame.toggleDistractionFree(); require(strip->IsShown(),"focus restore restores rotated tab strip");
    frame.startupHideTabbar_ = true; frame.UpdateTabVisibility();
    require(!strip->IsShown() && book->GetTabCtrlHeight() == 0,"startup hidden tabbar applies to both orientations");
    frame.startupHideTabbar_ = false; frame.UpdateTabVisibility();
    auto previousSize = frame.GetSize();
    settings.tabMultiLine = true; settings.tabCompactLength = 0;
    frame.SetSize(760,300); require(frame.app_.setSettings(settings),"apply vertical multiline tabs");
    wxTheApp->Yield(true); frame.RefreshVerticalTabs();
    require(strip->columnCount() > 1 && strip->rowRect(strip->rows().size()-1).x > strip->rowRect(0).x,
        "vertical multiline creates multiple actual tab columns");
    const auto orderBeforeDrag = frame.GroupOrder(book); const auto targetPoint = bodyPoint(strip->rowRect(strip->rows().size()-1));
    mouse(wxEVT_LEFT_DOWN,bodyPoint(strip->rowRect(0))); mouse(wxEVT_LEFT_UP,targetPoint);
    require(frame.GroupOrder(book).back() == orderBeforeDrag.front(),"rotated tabs drag across columns using actual hit geometry");
    frame.SetSize(previousSize);
    settings.tabVertical = false; settings.tabMultiLine = true; settings.tabCompactLength = 0;
    require(frame.app_.setSettings(settings) && (book->GetWindowStyleFlag() & wxAUI_NB_MULTILINE) &&
        !strip->IsShown(),"horizontal multiline mode returns to actual native notebook layout");
    const auto tabMenu = (root/"tabContextMenu.xml").u8string();
    require(writeFileAtomic(tabMenu,R"XML(<NotepadPlus><TabContextMenu>
        <Item FolderName="Move" MenuEntryName="View" MenuItemName="Move to Start" ItemNameAs="First"/>
        <Item id="0"/><Item id="44112" ItemNameAs="Colour 2"/>
        </TabContextMenu></NotepadPlus>)XML",error),"write original tab menu fixture");
    auto imported = frame.app_.settings();
    require(readNppConfiguration(tabMenu,imported,error) && imported.customTabContextMenu &&
        imported.tabContextMenu.size() == 3 && imported.tabContextMenu[0].command == CmdTabMoveFirst &&
        imported.tabContextMenu[2].command == CmdTabColor2 && frame.app_.setSettings(imported),
        ("original tab context migration resolves names folders colour IDs and separators: "+error).c_str());
    frame.SelectDocument(ids[0]); wxMenu actualTabMenu;
    require(frame.BuildContextMenu(actualTabMenu,true) && actualTabMenu.GetMenuItemCount() == 3,
        "actual tab context menu uses migrated structure");
    wxCommandEvent colour(wxEVT_MENU,actualTabMenu.FindItemByPosition(2)->GetId()); actualTabMenu.ProcessEvent(colour);
    require(frame.tabDecorations_[ids[0]].second == TabColours::palette(1),"migrated tab menu executes ordinary colour command");
    require(saveSettings((root/"tabs.settings").u8string(),imported) &&
        loadSettings((root/"tabs.settings").u8string(),restored) && restored.tabMultiLine && restored.tabReduced &&
        restored.tabContextMenu.size() == 3,"tab layout and original menu persist through strict settings round trip");
    invoke(CmdDocumentList); invoke(CmdFunctionList);
    auto &documentsPane = frame.projectManager_.GetPane(frame.workspace_->documentPanel());
    auto &functionsPane = frame.projectManager_.GetPane(frame.workspace_->functionPanel());
    require(documentsPane.IsShown() && functionsPane.IsShown() && documentsPane.window != functionsPane.window &&
        documentsPane.name != functionsPane.name,"document and function panels are simultaneously independently docked");
    documentsPane.Float().FloatingPosition(wxPoint(60,60)); frame.projectManager_.Update();
    const auto perspective = frame.projectManager_.SavePerspective();
    documentsPane.Dock(); frame.projectManager_.Update();
    auto *list = wxDynamicCast(wxWindow::FindWindowByName("document_list",frame.workspace_->documentPanel()),wxListCtrl);
    require(list != nullptr,"document panel exposes actual list control");
    auto documentRows = frame.app_.documents();
    frame.workspace_->updateDocuments(documentRows,ids[0]);
    const auto row = list->FindItem(-1,static_cast<wxUIntPtr>(ids[0]));
    require(row != -1 && list->GetItemBackgroundColour(row) == tabWxColour(TabColours::resolve(TabColours::palette(1),frame.app_.settings())),
        "ordinary document list row follows the chosen tab palette");
    imported = frame.app_.settings();
    LanguageStyle tabColour{"*",0,-1,0x0000ff}; tabColour.name = "Tab color 2";
    imported.styles.push_back(tabColour);
    require(frame.app_.setSettings(imported) && list->GetItemBackgroundColour(row) == tabWxColour(0xff0000),
        "visible document list immediately repaints a changed palette entry");
    const auto fullMenu = std::filesystem::path(__FILE__).parent_path()/"fixtures"/"npp-tabContextMenu.xml";
    require(readNppConfiguration(fullMenu.u8string(),imported,error) && imported.tabContextMenu.size() == 39 &&
        frame.app_.setSettings(imported),("entire original tab menu sample imports without dropped commands: "+error).c_str());
    wxMenu complete;
    require(frame.BuildContextMenu(complete,true) &&
        complete.FindItem(frame.MenuBar()->FindItem(CmdSystemReadOnly)->GetItemLabelText()) != wxNOT_FOUND &&
        complete.FindItem("Open Containing Folder in cmd") != wxNOT_FOUND &&
        complete.FindItem("Open Containing Folder in PowerShell") != wxNOT_FOUND,
        "complete original sample exposes file attribute and terminal actions");
    frame.SelectDocument(diskId); invoke(CmdTabColor5);
    frame.app_.checkpoint();
    require(frame.projectManager_.LoadPerspective(perspective) && documentsPane.IsFloating() && functionsPane.IsShown(),
        "independent document floating layout restores without hiding function panel");
    documentsPane.Dock(); frame.projectManager_.Update();
    std::fprintf(stderr,"[main-tabs] window parity teardown\n");
    // All fixtures are saved and clean, so destruction does not need a user prompt.
    }
    MainFrame reopened((root/"state").u8string()); reopened.Show();
    const auto documents = reopened.app_.documents();
    const auto restoredColour = std::find_if(documents.begin(),documents.end(),[&](const auto &doc) {
        return doc.path == (root/"file10.txt").u8string();
    });
    require(restoredColour != documents.end() && restoredColour->tabColor == TabColours::palette(1),
        "palette identity survives actual main window session re-open");
    require(reopened.diskDocs_.size() == 1,"palette fixture restores paged document");
    auto *restoredDisk = reopened.diskDocs_.begin()->second; awaitDiskEditorFrame(*restoredDisk);
    require(restoredDisk->tabColor() == TabColours::palette(4),"paged palette identity survives session re-open");
}

inline void runMainTabsTests(const std::filesystem::path &temp) {
    struct SaveAllHook final : wxModalDialogHook {
        int Enter(wxDialog *dialog) override {
            return dialog->GetTitle() == "全部保存" ? wxID_YES : wxID_NONE;
        }
    } saveAllHook;
    saveAllHook.Register();
    runWindowTabParityTests(temp);
    std::fprintf(stderr,"[main-tabs] window parity complete\n");
    namespace fs = std::filesystem;
    const auto root = temp/"main-tabs";
    fs::create_directories(root);
    const auto path = root/"functions.py";
    { std::ofstream out(path,std::ios::binary); out << "def beginning():\n    pass\n" << std::string(180000,'\n') << "def ending():\n    pass\n"; }
    const auto stateRoot = (root/"state").u8string();
    const char *stage = "open paged notebook";
    auto await = [&](const auto &ready) {
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (!ready() && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        if (!ready()) std::fprintf(stderr,"[main-tabs] timeout stage=%s\n",stage);
        require(ready(),"main notebook asynchronous operation completes");
    };
    auto command = [](MainFrame &frame,int id) {
        wxCommandEvent event(wxEVT_MENU,id); frame.GetEventHandler()->ProcessEvent(event);
    };
    auto notebook = [](MainFrame &frame) {
        require(!frame.docs_.empty(),"main window has an ordinary page");
        return dynamic_cast<wxAuiNotebook *>(frame.docs_.begin()->second->GetParent());
    };
    {
        MainFrame frame(stateRoot); frame.Show();
        const auto oldStyle = frame.GetWindowStyleFlag();
        const auto oldRect = frame.GetRect();
        auto *oldMenu = frame.GetMenuBar();
        auto *toolbarControl = frame.FindWindowByName("editor_toolbar",&frame);
        require(toolbarControl != nullptr,"main window exposes its document toolbar");
        const bool toolbar = toolbarControl->IsShown(),status = frame.GetStatusBar()->IsShown();
        auto *restoreButton = wxWindow::FindWindowByName("restore_editor_chrome",&frame);
        require(restoreButton != nullptr,"editor chrome has a restore button");
        command(frame,CmdPostIt);
        require(!frame.GetMenuBar() && !frame.IsFullScreen() && (frame.GetWindowStyleFlag()&wxSTAY_ON_TOP) &&
            !(frame.GetWindowStyleFlag()&wxCAPTION) && !toolbarControl->IsShown() && !frame.GetStatusBar()->IsShown() &&
            restoreButton->IsShown() && frame.GetSize() == oldRect.GetSize(),"sticky mode hides chrome and stays on top without maximizing");
        wxCommandEvent restore(wxEVT_BUTTON,restoreButton->GetId());
        restoreButton->GetEventHandler()->ProcessEvent(restore);
        require(frame.GetWindowStyleFlag() == oldStyle && frame.GetMenuBar() == oldMenu &&
            toolbarControl->IsShown() == toolbar && frame.GetStatusBar()->IsShown() == status &&
            !restoreButton->IsShown(),"sticky restore button restores original chrome and top state");
        auto *tabs = notebook(frame); require(tabs,"main document notebook exists");
        for (const auto &name : {"ordinary.txt","second.txt"}) {
            const auto file = root/name;
            { std::ofstream out(file,std::ios::binary); out << name << '\n'; }
            frame.app_.openPath(file.u8string());
        }
        PagedSession state; state.path = path.u8string(); state.encoding = "UTF-8"; state.tabIndex = 0; state.selected = true;
        frame.restorePagedSessions({state});
        require(frame.diskDocs_.size() == 1 && tabs->GetPageCount() == 3,"paged file joins ordinary notebook");
        auto *disk = frame.diskDocs_.begin()->second;
        await([&] { return !disk->busy(); });
        DiskDocument::Location pageLocation; DiskDocument::Progress marginProgress; std::string marginError;
        require(disk->document()->location(disk->page().begin,pageLocation,marginProgress,marginError),
            "resolve source line for paged margin labels");
        for (intptr_t row : {intptr_t(0),disk->editor()->send(SCI_GETLINECOUNT)-1}) {
            const auto size = disk->editor()->send(SCI_MARGINGETTEXT,row);
            std::string label(static_cast<size_t>(size)+1,0);
            disk->editor()->send(SCI_MARGINGETTEXT,row,reinterpret_cast<intptr_t>(label.data()));
            label.resize(static_cast<size_t>(size));
            require(label == std::to_string(pageLocation.line+row),
                "paged first and final projected lines retain full-source margin labels");
        }
        require(disk->GetParent() == tabs && !disk->IsTopLevel() && frame.app_.activeDocument() == 0,
            "paged notebook selection deactivates ordinary command target");
        command(frame,CmdFontSizeBase+18); command(frame,CmdFontWeightBase+4); command(frame,CmdFontItalic);
        require(disk->editor()->send(SCI_STYLEGETSIZE,STYLE_DEFAULT) == 18 &&
            disk->editor()->send(SCI_STYLEGETWEIGHT,STYLE_DEFAULT) == 500 &&
            disk->editor()->send(SCI_STYLEGETITALIC,STYLE_DEFAULT) == 1 &&
            frame.docs_.begin()->second->send(SCI_STYLEGETSIZE,STYLE_DEFAULT) == 18,
            "font menu updates active paged and ordinary editors through shared preferences");
        disk->setSelection(4,13);
        stage = "uppercase paged selection";
        command(frame,CmdUpperCase); await([&] { return !disk->busy(); });
        std::string bytes,error;
        require(disk->document()->read(0,25,bytes,error) && bytes.find("BEGINNING") != std::string::npos,
            "main uppercase targets complete paged document");
        require(frame.app_.textSnapshot(frame.docs_.begin()->first) == "ordinary.txt\n","ordinary page remains untouched by paged commands");
        stage = "undo paged selection"; command(frame,CmdUndo); await([&] { return !disk->busy(); });
        require(disk->document()->read(0,25,bytes,error) && bytes.find("beginning") != std::string::npos,
            "main undo routes to paged undo history");
        command(frame,CmdNextTab);
        require(frame.app_.activeDocument() == frame.docs_.begin()->first,"next tab visits ordinary document in mixed order");
        command(frame,CmdPrevTab);
        require(tabs->GetCurrentPage() == disk && frame.app_.activeDocument() == 0,"previous tab visits paged document");
        disk->setSelection(4,13); command(frame,CmdUpperCase); await([&] { return !disk->busy(); });
        wxMenu *windowMenu = nullptr;
        require(frame.GetMenuBar()->FindItem(CmdWindowManager,&windowMenu) && windowMenu,
            "locate the actual Window menu independently of Help placement");
        wxMenuEvent opened(wxEVT_MENU_OPEN,0,windowMenu);
        frame.GetEventHandler()->ProcessEvent(opened);
        const int windowEntry = opened.GetMenu()->FindItem(tabs->GetPageText(tabs->GetSelection()));
        require(windowEntry != wxNOT_FOUND,"window menu contains the actual paged tab title");
        command(frame,CmdNextTab);
        command(frame,windowEntry);
        require(tabs->GetCurrentPage() == disk,"window list uses visible mixed tab order");
        command(frame,CmdSaveAll); await([&] { return !disk->busy() && !disk->hasUnsavedChanges(); });
        { std::ifstream in(path); std::getline(in,bytes); require(bytes == "def BEGINNING():","Save All persists paged edits"); }
        FindRequest query; query.find = "ending"; query.matchCase = true; query.cancelled = false; query.action = FindAction::FindAllOpen;
        frame.app_.performFind(query);
        if (frame.app_.searchResults().size() != 1 || !frame.app_.searchResults()[0].rawOffsets ||
            frame.app_.searchResults()[0].start <= DiskDocument::PageBytes) {
            const auto message = frame.GetStatusBar()->GetStatusText();
            const auto status = message.ToUTF8();
            std::fprintf(stderr,"[main-tabs] all-open hits=%zu status=%s error=%s\n",frame.app_.searchResults().size(),
                status.data(),frame.app_.macroSearchError().c_str());
            for (const auto &hit : frame.app_.searchResults())
                std::fprintf(stderr,"[main-tabs] path=%s offset=%lld raw=%d\n",hit.path.c_str(),static_cast<long long>(hit.start),hit.rawOffsets);
        }
        require(frame.app_.searchResults().size() == 1 && frame.app_.searchResults()[0].rawOffsets &&
            frame.app_.searchResults()[0].start > DiskDocument::PageBytes,"all-open search includes the complete paged snapshot");
        frame.app_.selectSearchResult(0); await([&] { return !disk->busy(); });
        require(tabs->GetCurrentPage() == disk && disk->selectionRange().begin > DiskDocument::PageBytes,
            "all-open search result activates and navigates the paged tab");
        auto *historyControl=wxWindow::FindWindowByName("search_result_history",&frame);
        auto *historyPanel=historyControl ? dynamic_cast<SearchResultsPanel *>(historyControl->GetParent()) : nullptr;
        require(historyPanel,"main search history uses actual native result control");
        const auto historyCount=historyPanel->batchCount();
        query.action=FindAction::FindAllCurrent; disk->performFind(query);
        await([&] { return !disk->busy(); });
        require(historyPanel->batchCount()==historyCount+1 && frame.app_.searchResults().size()==1 &&
            frame.app_.searchResults()[0].rawOffsets &&
            frame.app_.searchResults()[0].snippet.substr(frame.app_.searchResults()[0].snippetMatchBegin,
                frame.app_.searchResults()[0].snippetMatchEnd-frame.app_.searchResults()[0].snippetMatchBegin)=="ending",
            "paged find-all publishes exact source matches into shared folded search history");
        WorkspacePanel *workspace = nullptr;
        std::function<void(wxWindow *)> findWorkspace = [&](wxWindow *parent) {
            for (auto *child : parent->GetChildren()) {
                if (auto *panel = dynamic_cast<WorkspacePanel *>(child)) workspace = panel;
                else findWorkspace(child);
            }
        };
        findWorkspace(&frame); require(workspace,"main workspace panel exists");
        command(frame,CmdFunctionList);
        await([&] { return workspace->symbolItems().size() == 2 && !workspace->symbolsBusy(); });
        wxTreeEvent symbol(wxEVT_TREE_SEL_CHANGED,workspace->symbolList(),workspace->symbolItems()[0]);
        workspace->symbolList()->GetEventHandler()->ProcessEvent(symbol);
        await([&] { return !disk->busy(); });
        require(disk->page().begin < DiskDocument::PageBytes,"function sidebar navigates global paged source positions");
        command(frame,CmdReadOnly);
        disk->gotoLine(180003); await([&] { return !disk->busy(); });
        require(disk->editor()->send(SCI_GETREADONLY) && disk->page().begin > DiskDocument::PageBytes &&
            disk->editor()->send(SCI_GETLENGTH) > 0,"readonly paged tab still reloads and navigates its projection");
        command(frame,CmdReadOnly);
        command(frame,CmdCloneOtherView); await([&] { return !disk->busy(); });
        require(frame.tabGroup(1)->GetPageCount() == 1 && disk->views()->externalSecondary() &&
            disk->editor() == disk->views()->secondary() && frame.app_.activeDocument() == 0,
            "paged clone shares the source and selects its independent secondary projection");
        disk->setSelection(4,13); await([&] { return !disk->busy(); });
        command(frame,CmdLowerCase); await([&] { return !disk->busy(); });
        command(frame,CmdSwitchView); await([&] { return !disk->busy(); });
        command(frame,CmdUndo); await([&] { return !disk->busy(); });
        require(disk->document()->read(0,25,bytes,error) && bytes.find("BEGINNING") != std::string::npos,
            "paged owner undo reverses cloned operation through one disk history");
        command(frame,CmdSwitchView); await([&] { return !disk->busy(); });
        command(frame,CmdClose); await([&] { return !disk->busy(); });
        require(frame.diskDocs_.size() == 1 && !disk->views()->externalSecondary() && tabs->GetPageCount() == 3,
            "closing paged clone retains the complete owner document");
        command(frame,CmdPinTab);
        require(disk->pinned() && tabs->GetPageText(tabs->FindPage(disk)).StartsWith("[固定]"),
            "main pin command updates paged notebook title and state");
        command(frame,CmdCloneOtherView); await([&] { return !disk->busy(); });
        command(frame,CmdClose); await([&] { return !disk->busy(); });
        require(frame.diskDocs_.size() == 1 && !disk->views()->externalSecondary(),
            "original direct close removes a pinned cloned tab while keeping its owner");
        tabs->SetSelection(tabs->FindPage(disk)); wxTheApp->ProcessPendingEvents();
        // Move the paged page between two normal pages; checkpoint must retain this exact order.
        tabs->GetActiveTabCtrl()->MovePage(disk,1);
        wxAuiNotebookEvent moved(wxEVT_AUINOTEBOOK_DRAG_DONE,tabs->GetId());
        frame.GetEventHandler()->ProcessEvent(moved);
        auto states = frame.pagedSessions(true);
        require(states.size() == 1 && states[0].tabIndex == 1 && states[0].selected,"paged checkpoint captures mixed order and selection");
        frame.app_.checkpoint();
    }
    {
        MainFrame frame(stateRoot); frame.Show();
        require(frame.diskDocs_.size() == 1,"startup restores paged notebook entry");
        auto *disk = frame.diskDocs_.begin()->second;
        await([&] { return !disk->busy(); });
        auto *tabs = notebook(frame);
        const auto states = frame.pagedSessions(true);
        require(states[0].tabIndex == 1 && states[0].selected && tabs->GetCurrentPage() == disk,
            "startup restores mixed notebook position and selected paged page");
        require(disk->pinned() && tabs->GetPageText(tabs->FindPage(disk)).StartsWith("[固定]"),
            "startup restores paged pin state and title");
        command(frame,CmdPinTab);
        const auto count = frame.diskDocs_.size();
        frame.app_.openPath(path.u8string());
        require(frame.diskDocs_.size() == count && tabs->GetCurrentPage() == disk,
            "opening existing small paged file activates its notebook page");
        command(frame,CmdCloseOthers);
        await([&] { return frame.docs_.empty() && frame.diskDocs_.size() == 1; });
        require(tabs->GetPageCount() == 1 && tabs->GetCurrentPage() == disk,
            ("close others respects paged selection: count="+std::to_string(tabs->GetPageCount())+
                " selected="+std::to_string(tabs->GetSelection())+" disk="+std::to_string(tabs->FindPage(disk))).c_str());
        command(frame,CmdClose);
        await([&] { return frame.diskDocs_.empty() && frame.docs_.size() == 1; });
        require(tabs->GetPageCount() == 1,"closing final paged document creates one empty ordinary page");
    }
    {
        MainFrame frame((root/"paged-groups-state").u8string()); frame.Show();
        PagedSession state; state.path = path.u8string(); state.encoding = "UTF-8"; state.selected = true;
        frame.restorePagedSessions({state}); auto *disk = frame.diskDocs_.begin()->second;
        await([&] { return !disk->busy(); });
        command(frame,CmdCloneOtherView); await([&] { return !disk->busy(); });
        disk->gotoLine(180003); await([&] { return !disk->busy(); });
        const auto saved = frame.pagedSessions(true);
        require(saved[0].tabs.present && saved[0].tabs.group == 0 && saved[0].tabs.cloneIndex == 0 &&
            saved[0].tabs.activeGroup == 1 && saved[0].views[1].begin > DiskDocument::PageBytes,
            "paged checkpoint retains clone membership and its remote position");
        frame.app_.checkpoint();
    }
    {
        MainFrame frame((root/"paged-groups-state").u8string()); frame.Show();
        require(frame.diskDocs_.size() == 1,"startup restores one disk owner for both cloned pages");
        auto *disk = frame.diskDocs_.begin()->second; await([&] { return !disk->busy(); });
        require(frame.tabGroup(1)->GetPageCount() == 1 && disk->views()->externalSecondary() &&
            disk->editor() == disk->views()->secondary() && disk->page().begin > DiskDocument::PageBytes,
            "startup restores selected paged clone and its independent global page");
    }
    {
        MainFrame frame((root/"groups-state").u8string()); frame.Show();
        const auto a = root/"group-a.txt",b = root/"group-b.txt";
        { std::ofstream out(a,std::ios::binary); out << "A\n"; }
        { std::ofstream out(b,std::ios::binary); out << "B\n"; }
        frame.app_.openPath(a.u8string()); const int aId = frame.app_.activeDocument();
        frame.app_.openPath(b.u8string()); const int bId = frame.app_.activeDocument();
        command(frame,CmdMoveOtherView);
        auto *left = frame.tabGroup(0),*right = frame.tabGroup(1);
        require(left->GetPageCount() == 1 && right->GetPageCount() == 1 &&
            right->GetCurrentPage() == frame.docs_.at(bId),"move creates independently selected document groups");
        frame.docs_.at(aId)->primary()->SetFocus(); wxYieldIfNeeded();
        frame.send(aId,SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("a"));
        require(frame.app_.activeDocument() == aId && frame.app_.textSnapshot(bId) == "B\n",
            "focus and typing in A preserve B's content");
        command(frame,CmdSwitchView);
        frame.send(bId,SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("b"));
        command(frame,CmdCloneOtherView);
        auto *views = frame.docs_.at(bId);
        require(left->GetPageCount() == 2 && right->GetPageCount() == 1 && views->externalSecondary(),
            "clone adds a second group page without a second document");
        require(views->primary()->GetDocPointer() == views->secondary()->GetDocPointer(),
            "cloned controls own the same Scintilla document");
        views->secondary()->send(SCI_BEGINUNDOACTION);
        views->secondary()->send(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("c"));
        views->secondary()->send(SCI_ENDUNDOACTION);
        command(frame,CmdSwitchView); command(frame,CmdUndo);
        require(frame.app_.textSnapshot(bId) == "B\nb","undo in owner reverses an edit made in cloned view");
        command(frame,CmdSwitchView);
        views->secondary()->send(SCI_SETSELECTION,2,1);
        command(frame,CmdSaveAll);
        frame.app_.checkpoint();
    }
    {
        MainFrame frame((root/"groups-state").u8string()); frame.Show(); wxYieldIfNeeded();
        auto *left = frame.tabGroup(0),*right = frame.tabGroup(1);
        require(left->GetPageCount() == 2 && right->GetPageCount() == 1,"startup restores both independent tab groups and clone");
        int bId = 0;
        for (const auto &doc : frame.app_.documents()) if (doc.path.find("group-b.txt") != std::string::npos) bId = doc.id;
        require(bId && frame.docs_.at(bId)->externalSecondary() && frame.app_.activeDocument() == bId,
            "startup restores active clone as application command target");
        auto *views = frame.docs_.at(bId);
        require(views->activeView() == views->secondary() && views->secondary()->send(SCI_GETANCHOR) == 1 &&
            views->secondary()->send(SCI_GETCURRENTPOS) == 2,"startup restores cloned selection independently");
        command(frame,CmdClose);
        require(frame.docs_.count(bId) && !views->externalSecondary() && right->GetPageCount() == 1 &&
            left->GetPageCount() == 1,"closing clone keeps owner and shared content");
        command(frame,CmdSwitchView); command(frame,CmdCloneOtherView); command(frame,CmdSwitchView);
        command(frame,CmdClose);
        require(frame.docs_.count(bId) && !views->externalSecondary() && right->GetPageCount() == 0 &&
            left->GetPageCount() == 2 && frame.app_.activeDocument() == bId,
            "closing owner promotes remaining clone without closing document");
    }
    {
        const auto imported = root/"original-groups.xml";
        { std::ofstream out(imported);
          out << "<NotepadPlus><Session activeView=\"1\"><mainView activeIndex=\"0\">"
              "<File filename=\"group-a.txt\" lang=\"Normal Text\" encoding=\"-1\" startPos=\"0\" endPos=\"1\"/>"
              "</mainView><subView activeIndex=\"1\">"
              "<File filename=\"group-b.txt\" lang=\"Normal Text\" encoding=\"-1\" startPos=\"0\" endPos=\"1\"/>"
              "<File filename=\"group-a.txt\" lang=\"Normal Text\" encoding=\"-1\" startPos=\"1\" endPos=\"2\"/>"
              "</subView></Session></NotepadPlus>"; }
        MainFrame frame((root/"original-groups-state").u8string()); frame.Show();
        std::string error;
        require(frame.app_.importNppSession(imported.u8string(),false,error),error.c_str());
        require(frame.docs_.size() == 2 && frame.tabGroup(0)->GetPageCount() == 1 && frame.tabGroup(1)->GetPageCount() == 2,
            "original mainView and subView restore separate groups and deduplicate cloned file contents");
        int aId = 0,bId = 0;
        for (const auto &doc : frame.app_.documents()) {
            if (doc.path.find("group-a.txt") != std::string::npos) aId = doc.id;
            if (doc.path.find("group-b.txt") != std::string::npos) bId = doc.id;
        }
        require(aId && bId && frame.docs_.at(bId)->GetParent() == frame.tabGroup(1) &&
            frame.docs_.at(aId)->externalSecondary() && frame.app_.activeDocument() == aId &&
            frame.docs_.at(aId)->activeView() == frame.docs_.at(aId)->secondary(),
            "original active sub-view clone and sub-only document restore to their actual group");
    }
    {
        MainFrame frame((root/"batch-state").u8string()); frame.Show();
        const auto ordinary = root/"batch-ordinary.txt",paged = root/"batch-paged.txt";
        { std::ofstream out(ordinary,std::ios::binary); out << "普通\n"; }
        { std::ofstream out(paged,std::ios::binary); out << "分页😀\n"; }
        frame.app_.openPath(ordinary.u8string());
        PagedSession state; state.path = paged.u8string(); state.encoding = "UTF-8"; state.selected = true;
        frame.restorePagedSessions({state}); auto *disk = frame.diskDocs_.begin()->second;
        await([&] { return !disk->busy(); });
        std::string error,text;
        const auto version = disk->document()->version();
        require(!frame.ConvertAllEncoding("GBK",error) && disk->document()->version() == version,
            "unrepresentable paged input rejects the mixed batch before publication");
        for (const auto &doc : frame.app_.documents()) require(frame.app_.documentEncoding(doc.id) == "UTF-8",
            "failed paged conversion leaves all ordinary encoding settings intact");
        require(frame.ConvertAllEncoding("UTF-16 LE",error),error.c_str());
        await([&] { return !disk->busy(); });
        require(disk->document()->encoding() == "UTF-16 LE","mixed batch converts selected paged document");
        for (const auto &doc : frame.app_.documents()) require(frame.app_.documentEncoding(doc.id) == "UTF-16 LE",
            "mixed batch also converts every ordinary editable document");
        const auto diskId = frame.diskDocs_.begin()->first;
        require(frame.SnapshotDocument(diskId,text,error,1024) && text == "分页😀\n",
            "Markdown text provider reads complete paged content in its source encoding");
        auto context = disk->toolContext(root.u8string(),error);
        require(error.empty() && context.file == paged.u8string() && context.workspace == root.u8string() &&
            context.line == 1 && context.column >= 1,"external tool context belongs to selected paged file");
        const auto api = root/"batch.api";
        { std::ofstream out(api,std::ios::binary); out << "sample(value)\n"; }
        std::string loadedApi;
        require(frame.app_.importApiForLanguage(disk->apiLanguage(),api.u8string(),error) &&
            frame.app_.apiForLanguage(disk->apiLanguage(),loadedApi,error) && loadedApi == "sample(value)\n",
            "paged language API uses the same validated signature store");
        const auto comparePath = root/"batch-compare.txt";
        { std::ofstream out(comparePath,std::ios::binary); out << "合并😀\n"; }
        FolderSnapshot snapshot; require(disk->captureFolderSnapshot(snapshot,error),error.c_str());
        DiskComparisonFrame comparison(&frame,"当前文档",comparePath.u8string(),(root/"batch-comparison-cache").u8string(),
            {},{},frame.app_.settings().resources,snapshot.disk,
            [disk,version = snapshot.diskVersion](const DiskDocument &output,std::string &failure) {
                return disk->replaceSnapshot(version,output,failure);
            });
        comparison.Show();
        await([&] { comparison.poll(); return !comparison.busy(); });
        require(comparison.comparison() && !comparison.comparison()->hunks().empty(),"current paged comparison reads immutable snapshot");
        comparison.action("全部 右 → 左"); await([&] { comparison.poll(); return !comparison.busy(); });
        comparison.action("保存左侧"); await([&] { return !disk->busy(); });
        require(frame.SnapshotDocument(diskId,text,error,1024) && text == "合并😀\n" &&
            disk->document()->encoding() == "UTF-16 LE","paged comparison applies streamed merge and preserves encoding");
        disk->dispatchCommand(CmdUndo); await([&] { return !disk->busy(); });
        require(frame.SnapshotDocument(diskId,text,error,1024) && text == "分页😀\n",
            "paged current-document merge is fully undoable");
        command(frame,CmdSaveAll); await([&] { return !disk->busy(); });
        const auto entries = frame.app_.historyEntries();
        require(std::any_of(entries.begin(),entries.end(),[&](const auto &e) { return e.source == paged.u8string() && e.raw; }),
            "paged save is visible in common version manager with raw encoding metadata");
        VersionHistory store((root/"batch-state"/"history").u8string());
        const std::string block(65536,'h');
        constexpr uint64_t historySize = 17ull*1024*1024;
        require(store.captureStream("large-history.txt","large-history","UTF-8",historySize,
            [&](const FileByteSink &sink,std::string &) {
                for (uint64_t n = 0;n < historySize;n += block.size()) if (!sink(block.data(),block.size())) return false;
                return true;
            },true,{2,30,64},error),error.c_str());
        const auto history = store.list().front();
        const auto count = frame.diskDocs_.size();
        require(frame.app_.restoreVersion(history.id), "large common history restores as a paged unsaved copy");
        await([&] { return frame.diskDocs_.size() == count+1 && !frame.diskDocs_.rbegin()->second->busy(); });
        auto *restored = frame.diskDocs_.rbegin()->second;
        require(restored->document()->size() == historySize && restored->document()->modified() &&
            restored->document()->sourceMissing(),"large history restore keeps full content separate from source");
        restored->document()->read(0,8,text,error);
        require(text == std::string(8,'h'),"large history restore reads correct streamed bytes");
    }
}

inline void runFileOperationParityTests(const std::filesystem::path &temp) {
    const auto root = temp/"file-operations";
    std::filesystem::create_directories(root);
    std::string error,target;
    const auto source = root/"source.txt",selected = root/"中文 path.txt";
    require(writeFileAtomic(source.u8string(),"\"中文 path.txt\"\n./中文 path.txt\n",error) &&
        writeFileAtomic(selected.u8string(),"first\nsecond\nthird\n",error),"write file operation fixtures");
    {
        const auto path = (root/"readonly.txt").u8string();
        require(writeFileAtomic(path,"original\n",error),"write system readonly fixture");
        std::string saved;
        {
        TestHost host; host.configPath = (root/"readonly-state").u8string();
        App app(host); host.observer = &app; app.start(); app.openPath(path);
        const int id = app.activeDocument();
        app.onCommand(CmdSystemReadOnly);
        bool attribute = false;
        require(fileReadOnly(path,attribute,error) && attribute && app.systemReadOnly(id) &&
            host.sci(SCI_GETREADONLY) && !app.userReadOnly(id),"system readonly changes real file permission independently of editor state");
        host.text("attempt"); require(host.text() == "original\n","system readonly prevents editor modification");
        app.onCommand(CmdReadOnly); app.onCommand(CmdSystemReadOnly);
        require(app.userReadOnly(id) && !app.systemReadOnly(id) && host.sci(SCI_GETREADONLY),
            "clearing system readonly preserves independent editor readonly");
        app.onCommand(CmdReadOnly);
        require(!host.sci(SCI_GETREADONLY),"both readonly states must be cleared before editing");
        app.onCommand(CmdSystemReadOnly);
        app.onCommand(CmdReadOnlyAll); app.onCommand(CmdClearReadOnlyAll);
        require(app.systemReadOnly(id) && !app.userReadOnly(id) && host.sci(SCI_GETREADONLY),
            "clear-all user readonly preserves file attribute");
        require(toggleFileReadOnly(path,attribute,error) && !attribute,"external attribute change clears owner protection");
        app.pollFiles();
        require(!host.sci(SCI_GETREADONLY),"attribute-only changes update editor without requiring mtime or length change");
        host.sci(SCI_APPENDTEXT,8,reinterpret_cast<intptr_t>("pending\n"));
        app.onCommand(CmdSystemReadOnly); host.lastAlert.clear(); app.onCommand(CmdSave);
        require(!host.lastAlert.empty() && readFileBounded(path,100,saved,error) && saved == "original\n",
            "ordinary atomic save cannot overwrite a system readonly target");
        app.onCommand(CmdSystemReadOnly); app.onCommand(CmdSave);
        require(readFileBounded(path,100,saved,error) && saved == "original\npending\n","clearing attribute permits actual save");
        MacroStep attributeStep; attributeStep.kind = 1; attributeStep.message = CmdSystemReadOnly;
        require(app.saveNamedMacro("system-readonly",{attributeStep}),"system readonly is accepted in shared macro library");
        require(app.runNamedMacro("system-readonly") && app.systemReadOnly(id),"ordinary macro sets file attribute");
        require(app.runNamedMacro("system-readonly") && !app.systemReadOnly(id) && !host.sci(SCI_GETREADONLY),
            "macro can clear the file attribute while starting from a readonly document");
        app.onCommand(CmdSystemReadOnly);
        require(app.onCloseRequested(),"persist session with system-only readonly");
        }
        {
            TestHost second; second.configPath = (root/"readonly-state").u8string();
            App restored(second); second.observer = &restored; restored.start();
            require(restored.systemReadOnly(restored.activeDocument()) && !restored.userReadOnly(restored.activeDocument()) &&
                second.text() == saved,"session restores text and reads current file attributes independently of user state");
            restored.onCommand(CmdSystemReadOnly);
            require(!second.sci(SCI_GETREADONLY),"system-only readonly is not accidentally persisted as user readonly");
        }
    }
    {
        MainFrame frame((root/"paged-readonly-state").u8string(),false); frame.Show();
        const auto path = (root/"paged-readonly.txt").u8string();
        require(writeFileAtomic(path,"paged\n",error),"write paged file attribute fixture");
        auto *disk = frame.OpenDiskEditor(path,false); awaitDiskEditorFrame(*disk);
        auto command = [&](int id) { wxCommandEvent event(wxEVT_MENU,id); frame.ProcessWindowEvent(event); };
        command(CmdSystemReadOnly);
        require(disk->systemReadOnly() && !disk->userReadOnly() && disk->editor()->send(SCI_GETREADONLY),
            "main menu system readonly routes to selected paged editor");
        command(CmdReadOnly); command(CmdSystemReadOnly);
        require(!disk->systemReadOnly() && disk->userReadOnly() && disk->editor()->send(SCI_GETREADONLY),
            "paged user readonly survives removal of file attribute");
        command(CmdReadOnly);
        MacroStep attribute; attribute.kind = 1; attribute.message = CmdSystemReadOnly;
        require(disk->setMacro({attribute}),"paged attribute macro accepted");
        disk->playMacro(); awaitDiskEditorFrame(*disk);
        require(disk->macroError().empty() && disk->systemReadOnly(),"paged macro changes real file attribute");
        disk->playMacro(); awaitDiskEditorFrame(*disk);
        require(disk->macroError().empty() && !disk->systemReadOnly() && !disk->editor()->send(SCI_GETREADONLY),
            "paged macro clears attribute and restores editable controls");
        bool value = false; require(toggleFileReadOnly(path,value,error) && value,"externally enable paged file attribute");
        disk->refreshFileReadOnly();
        require(disk->systemReadOnly() && disk->editor()->send(SCI_GETREADONLY),"paged file attribute refresh updates effective readonly");
        require(toggleFileReadOnly(path,value,error) && !value,"restore paged file permissions");
        disk->refreshFileReadOnly();
        std::vector<std::string> args; std::string directory;
        frame.processLauncher_ = [&](const auto &arguments,std::string &,const std::string &cwd) {
            args = arguments; directory = cwd; return true;
        };
        command(CmdOpenTerminal);
        require(!args.empty() && std::filesystem::equivalent(std::filesystem::u8path(directory),root),
            "paged terminal action passes actual containing directory as process cwd");
    }
    {
        MainFrame frame((root/"trash-state").u8string(),false); frame.Show();
        const auto path = root/"trash-paged.txt";
        require(writeFileAtomic(path.u8string(),std::string(90000,'\n'),error),"create owned paged trash fixture");
        auto *disk = frame.OpenDiskEditor(path.u8string(),false); awaitDiskEditorFrame(*disk);
        const int id = frame.SelectedId();
        frame.TransferView(true);
        require(frame.clones_.count(id),"paged trash fixture has primary and secondary view");
        disk->setSelection(0,0); disk->replaceSelectionText("unsaved\n"); awaitDiskEditorFrame(*disk);
        disk->trashSource();
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (frame.diskDocs_.count(id) && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(!std::filesystem::exists(path) && !frame.diskDocs_.count(id) && !frame.clones_.count(id) &&
            !frame.TabOrder().empty(),"successful system trash closes both paged views and leaves a usable new tab");
    }
    {
        MainFrame frame((root/"native-drop-state").u8string(),false); frame.Show();
        frame.OpenInput(source.u8string());
        auto *view = frame.docs_.at(frame.SelectedId())->primary();
        const auto encoded = wxFileSystem::FileNameToURL(wxFileName(W(selected.u8string())));
        require(nativeDroppedFiles("# comment\r\n"+encoded+"\r\nhttps://example.com/a").size() == 1 &&
            U(nativeDroppedFiles(encoded).front()) == selected.u8string(),
            "GTK file URI list decodes Unicode spaces and excludes unrelated URLs");
        std::string dropBytes = U(encoded); SCNotification n{}; n.nmhdr.code = SCN_URIDROPPED; n.text = dropBytes.c_str();
        n.length = 1; // This field is not defined for URIDropped and must be ignored.
        view->notification(n); dropBytes.assign(dropBytes.size(),'x');
        wxTheApp->ProcessPendingEvents();
        require(frame.CurrentFilePath() == selected.u8string() && frame.docs_.size() == 2,
            "native file notification owns its payload and opens actual file through Main");
#ifdef __WXOSX_COCOA__
        const auto third = root/"原生 100% drop.txt";
        require(writeFileAtomic(third.u8string(),"native drop\n",error),"write literal native drop path");
        view = frame.docs_.at(frame.SelectedId())->primary();
        const auto textBeforeDrop = frame.app_.textSnapshot(frame.SelectedId());
        require(nativeEditorDropFiles(view,{source.u8string(),third.u8string()}),"actual Cocoa native content accepts file URL pasteboard");
        wxTheApp->ProcessPendingEvents();
        require(frame.CurrentFilePath() == third.u8string() && frame.docs_.size() == 3 &&
            view->GetText().ToStdString() == textBeforeDrop,
            "actual native multi-file drop opens tabs without inserting paths into text");
        int middleDown = 0,middleUp = 0;
        view->Bind(wxEVT_MIDDLE_DOWN,[&](wxMouseEvent &e) { require(e.MiddleDown(),"native middle down event"); ++middleDown; });
        view->Bind(wxEVT_MIDDLE_UP,[&](wxMouseEvent &e) { require(e.MiddleUp(),"native middle up event"); ++middleUp; });
        const auto caret = view->send(SCI_GETCURRENTPOS);
        nativeEditorMiddle(view,true); nativeEditorMiddle(view,false);
        require(middleDown == 1 && middleUp == 1 && view->send(SCI_GETCURRENTPOS) == caret,
            "actual Cocoa middle callbacks reach wx handlers without becoming left clicks");
        const auto paged = root/"drop-paged.txt";
        require(writeFileAtomic(paged.u8string(),std::string(90000,'\n'),error),"write paged native drop host");
        auto *disk = frame.OpenDiskEditor(paged.u8string(),false); awaitDiskEditorFrame(*disk);
        require(nativeEditorDropFiles(disk->editor(),{selected.u8string()}),"paged native content accepts file drop");
        wxTheApp->ProcessPendingEvents();
        require(frame.CurrentFilePath() == selected.u8string() && !disk->hasUnsavedChanges(),
            "paged native drop uses the same actual file-open route");
#endif
    }
    require(filenameAtCaret("prefix (file.txt:8)",13,{}) == "file.txt" &&
        filenameAtCaret("\"中文 path.txt\"",7,"./中文 path.txt") == "./中文 path.txt",
        "filename-at-caret preserves original asymmetric delimiters and explicit path selections");
    require(resolveSelectedPath("./中文 path.txt",source.u8string(),true,target,error) &&
        target == selected.u8string(),"selected relative path resolves against current document directory");
    require(!resolveSelectedPath("missing.txt",source.u8string(),true,target,error) && !error.empty(),
        "missing selected path returns readable error without a fabricated target");
    {
        const auto huge = std::string(1200000,'x')+" ./near.txt "+std::string(1200000,'y');
        require(filenameAtCaret([&](uint64_t p,size_t n,std::string &text,std::string &) {
            text = huge.substr(p,n); return true;
        },huge.size(),1200005,1024,target,error) && target == "./near.txt",
            "caret filename scans local delimiters inside a line larger than the input budget");
        require(!filenameAtCaret([&](uint64_t p,size_t n,std::string &text,std::string &) {
            text = huge.substr(p,n); return true;
        },huge.size(),500000,1024,target,error),"filename exceeding budget reports error instead of returning a truncated path");
        DiskDocument::Progress progress;
        const auto giant = root/"giant-utf16.txt";
        std::string bytes;
        require(TextEncoding::encode(huge,"UTF-16 LE",bytes,error) && writeFileAtomic(giant.u8string(),bytes,error),
            "write huge encoded line filename fixture");
        auto doc = DiskDocument::open(giant.u8string(),(root/"giant-cache").u8string(),progress,error);
        require(doc && diskFilenameAtCaret(*doc,2+1200005*2,1024,target,progress,error) && target == "./near.txt",
            "encoded paged caret filename scans complete local characters without reading entire line");
        doc->discard();
    }
#ifdef _WIN32
    _putenv_s("NS_PARITY_FILE_ROOT",root.u8string().c_str());
#else
    setenv("NS_PARITY_FILE_ROOT",root.u8string().c_str(),1);
#endif
    require(resolveSelectedPath("%NS_PARITY_FILE_ROOT%/中文 path.txt",source.u8string(),true,target,error) &&
        target == selected.u8string(),"original environment path expansion resolves actual Unicode file");
    {
        MainFrame frame((root/"state").u8string(),false); frame.Show(); frame.OpenInput(source.u8string());
        const int sourceId = frame.SelectedId();
        frame.send(sourceId,SCI_SETSEL,std::string("\"中文 path.txt\"\n").size(),static_cast<intptr_t>(frame.app_.documentLength(sourceId)-1));
        frame.fileCommand(CmdOpenSelectedFile);
        require(frame.CurrentFilePath() == selected.u8string(),"main selected-path action opens actual relative Unicode file");
        bool revealed = false; std::string launched;
        frame.fileLauncher_ = [&](bool reveal,const std::string &path,std::string &) { revealed = reveal; launched = path; return true; };
        frame.fileCommand(CmdRevealCurrentFile);
        require(revealed && launched == selected.u8string(),"current file manager action selects actual current file");
        frame.fileCommand(CmdDefaultViewer);
        require(!revealed && launched == selected.u8string(),"default viewer receives saved file path");
        frame.fileCommand(CmdCurrentFolderWorkspace);
        const auto roots = frame.workspace_->workspace().searchRoots();
        require(roots.size() == 1 && std::filesystem::equivalent(std::filesystem::u8path(roots[0]),root),
            "containing-folder action adds actual current folder to workspace");
        StartupOptions startup;
        require(parseStartupOptions({selected.u8string(),"-lpython","-n2","-c3","-ro"},startup,error),"parse startup options for real ordinary editor");
        frame.ApplyStartup(startup);
        require(frame.send(frame.SelectedId(),SCI_LINEFROMPOSITION,frame.send(frame.SelectedId(),SCI_GETCURRENTPOS,0,0),0) == 1 &&
            frame.send(frame.SelectedId(),SCI_GETCOLUMN,frame.send(frame.SelectedId(),SCI_GETCURRENTPOS,0,0),0) == 2 &&
            frame.send(frame.SelectedId(),SCI_GETREADONLY,0,0),"startup applies original line column and read-only state to real editor");
        require(frame.app_.documents().back().language == "python","startup language overrides extension");
        StartupOptions viewFlags; viewFlags.hideTabbar = true; viewFlags.title = "title-parity";
        frame.ApplyStartup(viewFlags);
        frame.settingsChanged(frame.app_.settings());
        require(frame.tabs_->GetTabCtrlHeight() == 0 && !frame.MenuBar()->IsChecked(CmdTabbar),
            "startup hidden tab bar survives later preference refresh and menu reports actual visibility");
        frame.SelectDocument(sourceId); frame.SelectDocument(frame.app_.documents().back().id);
        require(frame.GetTitle().Contains("title-parity"),"startup title suffix survives ordinary tab activation");
        std::vector<std::string> arguments;
        frame.processLauncher_ = [&](const auto &args,std::string &,const std::string &) { arguments = args; return true; };
        frame.fileCommand(CmdLoadNewInstance);
        require(!arguments.empty() && arguments.back() == selected.u8string() &&
            std::find(arguments.begin(),arguments.end(),"-nosession") != arguments.end() &&
            std::find(arguments.begin(),arguments.end(),"-n2") != arguments.end() &&
            std::find(arguments.begin(),arguments.end(),"-c3") != arguments.end() &&
            std::find(arguments.begin(),arguments.end(),"-lpython") != arguments.end(),
            "new instance preserves original language and caret arguments with literal file path");
        require(frame.docs_.size() == 2,"load-in-new-instance retains original tab");
        frame.send(frame.SelectedId(),SCI_SETREADONLY,0,0);
        frame.send(frame.SelectedId(),SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("changed"));
        arguments.clear(); frame.fileCommand(CmdMoveNewInstance);
        require(arguments.empty() && frame.docs_.size() == 2,"dirty document cannot move to new instance");
        frame.app_.onCommand(CmdUndo);
        frame.fileCommand(CmdMoveNewInstance);
        require(!arguments.empty() && frame.docs_.size() == 1,"clean document moves only after successful launch");
    }
    {
        MainFrame frame((root/"paged-state").u8string(),false); frame.Show();
        const auto paged = root/"paged.txt";
        require(writeFileAtomic(paged.u8string(),std::string(90000,'\n')+"./中文 path.txt\n",error),"write remote paged path fixture");
        auto *disk = frame.OpenDiskEditor(paged.u8string(),false); awaitDiskEditorFrame(*disk);
        disk->setSelection(90000,90000+std::string("./中文 path.txt").size()); awaitDiskEditorFrame(*disk);
        frame.fileCommand(CmdOpenSelectedFile);
        require(frame.CurrentFilePath() == selected.u8string(),"paged path action reads remote whole-file selection");
        frame.SelectDocument(frame.IdOf(disk));
        StartupOptions startup;
        require(parseStartupOptions({paged.u8string(),"-p90008","-lpython","-ro"},startup,error),"parse whole-file byte-position startup");
        frame.ApplyStartup(startup);
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(20);
        while ((!frame.pendingStartup_.empty() || disk->busy()) && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents(); frame.ApplyPendingStartup();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        require(frame.pendingStartup_.empty() && !disk->busy() && disk->selectionCaret() == 90008 &&
            disk->editor()->send(SCI_GETREADONLY) && disk->symbolLanguage() == "python",
            "startup applies remote UTF-8 byte position language and read-only state after paged loading");
    }
    {
        const auto state = root/"no-session";
        std::filesystem::create_directories(state);
        {
            TestHost host; host.configPath = state.u8string(); App app(host); host.observer = &app;
            app.start(); app.openPath(source.u8string()); require(app.onCloseRequested(),"save original session fixture");
        }
        std::string before,after;
        require(readFileBounded((state/"session.nss").u8string(),1024*1024,before,error),"read original session before isolated startup");
        {
            TestHost host; host.configPath = state.u8string(); App app(host); host.observer = &app;
            app.start(false);
            require(app.documents().size() == 1 && app.documents()[0].path.empty(),"no-session startup does not restore prior files");
            app.openPath(selected.u8string()); app.checkpoint(); require(app.onCloseRequested(),"close no-session instance");
        }
        require(readFileBounded((state/"session.nss").u8string(),1024*1024,after,error) && before == after,
            "no-session startup leaves original automatic session bytes intact");
    }
    require(nppCommandId(42073) == CmdOpenSelectedFile && nppCommandId(41019) == CmdRevealCurrentFile &&
        nppCommandId(41025) == CmdCurrentFolderWorkspace && nppCommandId(10003) == CmdMoveNewInstance,
        "original file helper and instance IDs route to shared real actions");
    require(nppCommandId(41020) == CmdOpenTerminal && nppCommandId(41027) == CmdOpenPowerShell &&
        nppCommandId(42033) == CmdSystemReadOnly,"original terminal and system attribute IDs map to real commands");
    {
        const auto path = (root/"tab-extra-commands.xml").u8string();
        require(writeFileAtomic(path,R"XML(<NotepadPlus><TabContextMenu>
            <Item FolderName="Open into" MenuEntryName="File" MenuItemName="cmd"/>
            <Item FolderName="Open into" MenuEntryName="File" MenuItemName="PowerShell"/>
            <Item MenuEntryName="Edit" MenuItemName="Read-Only Attribute in Windows"/>
            </TabContextMenu></NotepadPlus>)XML",error),"write original missing tab command fixture");
        EditorSettings settings;
        require(readNppConfiguration(path,settings,error) && settings.tabContextMenu.size() == 3 &&
            settings.tabContextMenu[0].command == CmdOpenTerminal && settings.tabContextMenu[1].command == CmdOpenPowerShell &&
            settings.tabContextMenu[2].command == CmdSystemReadOnly,"original complete-sample command names migrate without omissions");
    }
    {
        ToolSession process; ToolInvocation invocation;
        invocation.argv = {NS_PARITY_APP_EXECUTABLE,"--help"};
        require(process.start(invocation,error),"launch actual application startup help through native argv API");
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(15);
        while (!process.finished() && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded(); process.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        require(process.finished() && process.exitCode() == 0 &&
            process.output().find("-nosession") != std::string::npos &&
            process.output().find("-pUTF8_BYTE_POSITION") != std::string::npos,
            "actual built application parses help and exits successfully without a main window");
    }
}

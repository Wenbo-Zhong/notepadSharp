#pragma once
#include "WorkspacePanel.h"
#include "DiskEditor.h"
#include <chrono>
#include <thread>
inline void runNavigationPanelTests(const std::filesystem::path &root) {
    wxFrame parent(nullptr,wxID_ANY,"Function list tests");
    std::string feedback; uint64_t jumped = UINT64_MAX;
    auto *panel = new WorkspacePanel(&parent,[](const std::string &) {},[](int) {},
        [&](size_t p) { jumped = p; },[&](const std::string &s) { feedback = s; });
    auto await = [&](const std::function<bool()> &busy) {
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (busy()) {
            wxTheApp->Yield(true); panel->pollSymbols();
            require(std::chrono::steady_clock::now() < deadline,"function panel worker completes");
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        wxTheApp->Yield(true);
    };
    panel->requestSymbols(std::string(6*1024*1024,' ')+"\ndef old():\n pass\n","python",{});
    panel->requestSymbols("# newer revision\ndef current():\n pass\n","python",{});
    require(panel->symbolItems().empty(),"stale symbol targets disabled immediately");
    await([&] { return panel->symbolsBusy(); });
    require(feedback.empty() && panel->symbolItems().size() == 1 &&
        panel->symbolList()->GetItemText(panel->symbolItems()[0]).Contains("current"),"only latest asynchronous revision appears");
    wxTreeEvent click(wxEVT_TREE_SEL_CHANGED,panel->symbolList(),panel->symbolItems()[0]);
    panel->symbolList()->GetEventHandler()->ProcessEvent(click);
    require(jumped == std::string("# newer revision\ndef ").size(),"asynchronous result retains absolute byte offset");

    const auto directory = root/"function-config"; std::filesystem::create_directories(directory/"functionList");
    panel->configureNavigation(directory.u8string(),true,[] {});
    std::ofstream(directory/"functionList"/"python.xml") << R"XML(<NotepadPlus><functionList>
      <parser id="custom"><function mainExpr="task\s+\K\w+"><functionName><nameExpr expr="\w+"/></functionName>
      </function></parser></functionList></NotepadPlus>)XML";
    panel->requestSymbols("task Imported\n\ndef ignored(): pass","python",{});
    await([&] { return panel->symbolsBusy(); });
    require(panel->symbolItems().size() == 1 && panel->symbolList()->GetItemText(panel->symbolItems()[0]).Contains("Imported"),
        "stored original-format XML replaces built-in rules for that language");
    std::ofstream(directory/"functionList"/"python.xml") << "<broken/>";
    panel->requestSymbols("def ignored(): pass","python",{});
    await([&] { return panel->symbolsBusy(); });
    require(!feedback.empty() && panel->symbolItems().empty(),"invalid persisted rules report failure and clear stale targets");
    std::filesystem::remove(directory/"functionList"/"python.xml"); feedback.clear();
    {
        std::ofstream(directory/"functionList"/"mapped.xml") << R"XML(<NotepadPlus><functionList>
          <parser id="mapped"><function mainExpr="task\s+\K\w+"/></parser>
          </functionList></NotepadPlus>)XML";
        std::ofstream(directory/"functionList"/"overrideMap.xml") << R"XML(<NotepadPlus><functionList>
          <associationMap><association id="mapped.xml" langID="22"/>
          <association id="mapped.xml" userDefinedLangName="任务语言"/>
          </associationMap></functionList></NotepadPlus>)XML";
        panel->requestSymbols("task Mapped\n","python",{});
        await([&] { return panel->symbolsBusy(); });
        require(feedback.empty() && panel->symbolItems().size() == 1 &&
            panel->symbolList()->GetItemText(panel->symbolItems()[0]) == "Mapped  :1",
            "original numeric overrideMap reaches the actual function tree");
        panel->requestSymbols("task 自定义\n","udl:任务语言",{});
        await([&] { return panel->symbolsBusy(); });
        require(feedback.empty() && panel->symbolItems().size() == 1 &&
            panel->symbolList()->GetItemText(panel->symbolItems()[0]) == wxString::FromUTF8("自定义  :1"),
            "original named UDL overrideMap reaches the actual function tree");
        std::filesystem::remove(directory/"functionList"/"overrideMap.xml");
        std::filesystem::remove(directory/"functionList"/"mapped.xml");
        const auto source = root/"panel-map-import"; std::filesystem::create_directories(source);
        std::ofstream(source/"custom.xml") << R"XML(<NotepadPlus><functionList>
          <parser id="custom"><function mainExpr="TASK\s+\K\w+"/></parser></functionList></NotepadPlus>)XML";
        std::ofstream(source/"overrideMap.xml") << R"XML(<NotepadPlus><functionList>
          <associationMap><association id="custom.xml" langID="22"/></associationMap>
          </functionList></NotepadPlus>)XML";
        auto menu = panel->functionRulesMenu();
        require(menu->GetMenuItems()[4]->IsEnabled() && menu->GetMenuItems()[4]->GetItemLabel().Contains("overrideMap"),
            "function rules button exposes the original map import entry");
        std::string error;
        require(panel->importFunctionMap((source/"overrideMap.xml").u8string(),error),error.c_str());
        std::filesystem::remove_all(source);
        panel->requestSymbols("TASK Copied\n","python",{});
        await([&] { return panel->symbolsBusy(); });
        require(feedback.empty() && panel->symbolItems().size() == 1 &&
            panel->symbolList()->GetItemText(panel->symbolItems()[0]) == "Copied  :1",
            "graphical import handler copies referenced rules and refreshes the actual tree");
        menu = panel->functionRulesMenu();
        wxCommandEvent reset(wxEVT_MENU,menu->GetMenuItems()[2]->GetId()); menu->ProcessEvent(reset);
        panel->requestSymbols("def default_rule():\n pass\n","python",{});
        await([&] { return panel->symbolsBusy(); });
        require(feedback.empty() && panel->symbolItems().size() == 1 &&
            panel->symbolList()->GetItemText(panel->symbolItems()[0]) == "default_rule()  :1",
            "reset menu restores default rules after association import");
    }
    {
        const std::string css = "body {\n}\n.card {\n}\n";
        panel->requestSymbols(css,"css",{});
        await([&] { return panel->symbolsBusy(); });
        require(feedback.empty() && panel->symbolItems().size() == 2,"default upstream CSS parser reaches actual tree");
        auto menu = panel->functionRulesMenu();
        auto *original = menu->GetMenuItems()[1];
        require(original->IsEnabled() && original->GetItemLabel().Contains("原版"),"rules menu exposes packaged original selection");
        wxCommandEvent choose(wxEVT_MENU,original->GetId()); menu->ProcessEvent(choose);
        require(feedback.empty() && std::filesystem::exists(directory/"functionList"/"css.xml"),
            "original rule menu writes a persistent valid language override");
        panel->requestSymbols(css,"css",{}); await([&] { return panel->symbolsBusy(); });
        require(panel->symbolItems().size() == 2,"selected original rules remain active after worker restart");
        menu = panel->functionRulesMenu();
        wxCommandEvent reset(wxEVT_MENU,menu->GetMenuItems()[2]->GetId()); menu->ProcessEvent(reset);
        require(!std::filesystem::exists(directory/"functionList"/"css.xml"),"reset removes only the chosen language override");
        panel->requestSymbols(css,"css",{}); await([&] { return panel->symbolsBusy(); });
        require(panel->symbolItems().size() == 2,"reset restores packaged default for CSS");
        panel->configureNavigation(directory.u8string(),false,[] {});
        menu = panel->functionRulesMenu();
        require(!menu->GetMenuItems()[0]->IsEnabled() && !menu->GetMenuItems()[1]->IsEnabled() &&
            !menu->GetMenuItems()[2]->IsEnabled() && !menu->GetMenuItems()[4]->IsEnabled(),
            "read-only config cannot replace parser rules or map");
        panel->configureNavigation(directory.u8string(),true,[] {});
        panel->requestSymbols("subroutine run()\nend\n","f77",{}); await([&] { return panel->symbolsBusy(); });
        menu = panel->functionRulesMenu();
        require(feedback.empty() && panel->symbolItems().size() == 1,"fixed-form Fortran appears in the tree");
        wxCommandEvent selectFixed(wxEVT_MENU,menu->GetMenuItems()[1]->GetId()); menu->ProcessEvent(selectFixed);
        require(feedback.empty() && std::filesystem::exists(directory/"functionList"/"fortran77.xml"),
            "the packaged Fortran77 rule can be selected and saved");
        feedback.clear();
    }

    const auto source = root/"navigation-panel.py";
    std::ofstream(source) << "def original():\n pass\n";
    auto *disk = new DiskEditorFrame(&parent,source.u8string(),(root/"nav-panel-cache").u8string());
    await([&] { disk->poll(); return disk->busy(); });
    disk->editor()->send(SCI_INSERTTEXT,0,reinterpret_cast<intptr_t>("def unsaved():\n pass\n"));
    bool captured = false;
    disk->captureNavigation([&](std::unique_ptr<DiskDocument> snapshot,const std::string &language,const std::string &error) {
        require(error.empty() && snapshot != nullptr,("capture includes page draft: "+error).c_str());
        panel->requestSymbols(std::move(snapshot),language,{});
        captured = true;
    });
    await([&] { disk->poll(); return disk->busy() || !captured || panel->symbolsBusy(); });
    require(panel->symbolItems().size() == 2 && panel->symbolList()->GetItemText(panel->symbolItems()[0]).Contains("unsaved") &&
        panel->symbolList()->GetItemText(panel->symbolItems()[1]).Contains("original"),"paged symbols include unsaved page and rest of file");
    panel->updateSymbols("class Sample:\n def zebra(self):\n  pass\n def alpha(self):\n  pass\n","python");
    require(panel->symbolItems().size() == 2 &&
        panel->symbolList()->GetItemText(panel->symbolList()->GetItemParent(panel->symbolItems()[1])) == "Sample",
        "real function tree groups methods under class");
    EditorSettings sorted; sorted.functionSort = true; sorted.documentPathColumn = true; panel->configureLists(sorted);
    require(panel->symbolList()->GetItemText(panel->symbolItems()[0]).Contains("alpha"),"function name sorting changes real tree order");
    wxTreeEvent sortedClick(wxEVT_TREE_SEL_CHANGED,panel->symbolList(),panel->symbolItems()[0]);
    panel->symbolList()->GetEventHandler()->ProcessEvent(sortedClick);
    require(jumped == std::string("class Sample:\n def zebra(self):\n  pass\n def ").size(),"sorted class method retains source offset");
    panel->updateDocuments({{1,"one","/tmp/one.py","python",false},{2,"two","/else/two.cpp","cpp",false}},1);
    auto *documents = panel->documentList();
    require(documents->GetColumnCount() == 3 && documents->GetItemText(0,1) == ".py" &&
        documents->GetItemText(1,2) == "/else","document list has actual name extension path columns");
    documents->SetItemState(1,wxLIST_STATE_SELECTED,wxLIST_STATE_SELECTED);
    panel->updateDocuments({{1,"one","/tmp/one.py","python",true},{2,"two","/else/two.cpp","cpp",false}},1);
    require(panel->selectedDocuments() == std::vector<int>({1,2}),"timer refresh preserves multiple selected stable document IDs");
    sorted.documentExtWidth = 94; sorted.documentPathWidth = 177; panel->configureLists(sorted);
    require(documents->GetColumnWidth(1) == panel->FromDIP(94) && documents->GetColumnWidth(2) == panel->FromDIP(177) &&
        panel->selectedDocuments() == std::vector<int>({1,2}),"imported document column widths retain the selection");
    documents->SetColumnWidth(2,panel->FromDIP(203)); panel->readListPreferences(sorted);
    require(sorted.documentPathWidth == 203,"interactive list width is retained in preferences");
    std::vector<int> saved,closed;
    panel->configureDocumentActions([&](const auto &ids) { saved = ids; },[&](const auto &ids) { closed = ids; });
    for (const char *name : {"save_selected_documents","close_selected_documents"}) {
        auto *button = wxWindow::FindWindowByName(name,panel); require(button,"batch document button exists");
        wxCommandEvent event(wxEVT_BUTTON,button->GetId()); button->GetEventHandler()->ProcessEvent(event);
    }
    require(saved == std::vector<int>({1,2}) && closed == saved,"real batch buttons dispatch only selected document IDs");
    disk->detachSession(false); disk->Destroy(); wxTheApp->Yield(true);
    require(navigationLanguage("File.JAVA","cpp") == "java" && navigationLanguage("file.go","cpp") == "go" &&
        navigationLanguage("file.py","notepadsharp_custom","My language") == "udl:My language" &&
        navigationLanguage("file.ts","cpp") == "typescript" && navigationLanguage("file.c","cpp") == "c" &&
        navigationLanguage("file.f","f77") == "f77",
        "language routing separates shared lexers and user-defined rules");
    std::puts("Navigation panel tests passed");
}

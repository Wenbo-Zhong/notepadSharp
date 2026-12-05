#pragma once
#include "SessionArchive.h"

inline void runSessionViewTests(const std::filesystem::path &temp) {
    struct ViewsHost final : TestHost {
        std::vector<EditorViews *> views;
        int closeRequests = 0;
        int createEditor() override {
            if (!parent) {
                parent = new wxFrame(nullptr,wxID_ANY,"Session view tests",wxDefaultPosition,wxSize(800,600));
                parent->Show();
            }
            const int id = static_cast<int>(editors.size()+1);
            auto *v = new EditorViews(parent,[this,id](const SCNotification &n) {
                if (observer) observer->onNotify(id,&n);
            });
            v->SetSize(parent->GetClientSize());
            views.push_back(v); editors.push_back(v->primary()); return id;
        }
        intptr_t send(int doc,unsigned m,uintptr_t w,intptr_t l) override { return views.at(doc-1)->send(m,w,l); }
        void destroyEditor(int doc) override {
            delete views.at(doc-1); views.at(doc-1) = nullptr; editors.at(doc-1) = nullptr;
        }
        void showEditor(int doc) override {
            current = doc;
            for (size_t n = 0;n < views.size();++n) if (views[n]) views[n]->Show(n+1 == size_t(doc));
            views.at(doc-1)->focusEditor();
        }
        SessionViews sessionViews(int doc) override { return views.at(doc-1)->sessionState(); }
        void restoreSessionViews(int doc,const SessionViews &state) override { views.at(doc-1)->restoreSession(state); }
        bool prepareSessionReplacement() override { ++closeRequests; return true; }
    };
    ViewsHost h; App app(h); h.observer = &app; app.start();
    h.savePath = (temp/"ordinary-views.nss").u8string(); h.openPath = h.savePath;
    CustomLanguage language; language.name = "Portable UDL"; language.keywords = "head";
    language.foldOpen = "{"; language.foldClose = "}"; language.colours[1] = 0x123456;
    require(app.setCustomLanguages({language}) && app.chooseCustomLanguage(language.name),"configure portable ordinary language");
    std::string text = "head {\n  中文\n}\n";
    for (int n = 0;n < 150;++n) text += "tail text for scroll\n";
    h.text(text.c_str()); h.sci(SCI_COLOURISE,0,-1);
    auto *views = h.views.at(h.current-1); views->setDual(true,true); views->setMap(true);
    wxYieldIfNeeded();
    auto *primary = views->primary(),*secondary = views->secondary();
    primary->send(SCI_SETVIRTUALSPACEOPTIONS,SCVS_USERACCESSIBLE|SCVS_RECTANGULARSELECTION);
    primary->send(SCI_SETSELECTION,7,0); primary->send(SCI_ADDSELECTION,30,22);
    primary->send(SCI_ADDSELECTION,35,35); primary->send(SCI_SETSELECTIONNCARETVIRTUALSPACE,2,4);
    primary->send(SCI_SETSELECTIONNANCHORVIRTUALSPACE,2,4);
    primary->send(SCI_SETMAINSELECTION,1); primary->send(SCI_FOLDLINE,0,SC_FOLDACTION_CONTRACT);
    primary->send(SCI_HIDELINES,8,10); primary->send(SCI_MARKERADD,4,0);
    primary->send(SCI_SETFIRSTVISIBLELINE,40); primary->send(SCI_SETXOFFSET,17);
    secondary->send(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE);
    secondary->send(SCI_SETRECTANGULARSELECTIONANCHOR,37);
    secondary->send(SCI_SETRECTANGULARSELECTIONCARET,79);
    secondary->send(SCI_SETRECTANGULARSELECTIONCARETVIRTUALSPACE,5);
    secondary->send(SCI_SETFIRSTVISIBLELINE,70); secondary->send(SCI_SETXOFFSET,29);
    views->selectView(secondary); views->setSyncScroll(true);
    const auto before = views->sessionState();
    require(primary->send(SCI_GETSTYLEAT,0) == 2,"native fixture uses UDL keyword style");
    const auto serialized = [](const SessionViews &s) { std::ostringstream out; writeSessionViews(out,s); return out.str(); };
    require(before.views[0].selections.size() == 3 && before.views[1].mode == SC_SEL_RECTANGLE &&
        !before.views[0].folded.empty() && !before.views[0].hidden.empty(),"fixture has independent native view state");
    app.onCommand(CmdSaveSession);
    require(h.lastAlert.empty(),"save ordinary view archive");
    require(app.setCustomLanguages({}),"remove local UDL before restore");
    h.text("work after snapshot");
    app.onCommand(CmdLoadSession);
    views = h.views.at(h.current-1);
    require(h.text() == text && serialized(views->sessionState()) == serialized(before),
        "manual session round trip restores both native views including rectangle virtual space folds and scroll");
    require(app.customLanguages().size() == 1 && app.customLanguages()[0].colours[1] == 0x123456 &&
        views->primary()->send(SCI_GETSTYLEAT,0) == 2,"session embeds complete custom rules and applies restored lexer");
    // Corrupt a bounded native coordinate while keeping the archive envelope valid.
    std::string error; SessionArchive::Loaded archive; DiskDocument::Progress progress;
    require(SessionArchive::read(h.savePath,temp.u8string(),archive,app.settings().resources,progress,error),"read native session envelope");
    const auto section = archive.metadata.find("OrdinaryViews1 ");
    const auto original = serialized(before);
    auto corrupt = original;
    const auto selectionHeader = corrupt.find("3 1 0 ");
    require(selectionHeader != std::string::npos,"native fixture has explicit selection count and main");
    corrupt.replace(selectionHeader,6,"3 9 0 ");
    const auto stateAt = archive.metadata.find(original,section);
    require(stateAt != std::string::npos,"native fixture contains state payload");
    archive.metadata.replace(stateAt,original.size(),corrupt);
    require(SessionArchive::write(h.savePath,archive.metadata,{},app.settings().resources,progress,error),"write invalid coordinate envelope");
    const int requests = h.closeRequests;
    app.onCommand(CmdLoadSession);
    require(h.closeRequests == requests && h.text() == text && serialized(views->sessionState()) == serialized(before),
        "invalid ordinary state refuses before close and retains live work");
}

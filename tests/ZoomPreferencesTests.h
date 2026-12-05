#pragma once

inline void runZoomPreferencesTests(const std::filesystem::path &temp) {
    const auto root = temp/"zoom-preferences"; std::filesystem::create_directories(root);
    std::fprintf(stderr,"[zoom-preferences] original primary/secondary zoom import\n");
    const auto dispatch = [](MainFrame &frame,Command id) {
        wxCommandEvent event(wxEVT_MENU,id); frame.GetEventHandler()->ProcessEvent(event);
    };
    const auto config = (root/"config.xml").u8string();
    std::string error;
    require(writeFileAtomic(config,R"XML(<NotepadPlus><GUIConfigs>
        <GUIConfig name="ScintillaPrimaryView" zoom="3" zoom2="7" zoomSync="no"/>
        </GUIConfigs></NotepadPlus>)XML",error),"write original independent zoom preferences");
    {
    MainFrame frame((root/"state").u8string()); frame.Show();
    dispatch(frame,CmdNew); dispatch(frame,CmdMoveOtherView);
    NppImportReport report;
    require(frame.importNppConfiguration(config,report,error) && report.omitted.empty() &&
        frame.GroupEditor(0)->send(SCI_GETZOOM) == 3 && frame.GroupEditor(1)->send(SCI_GETZOOM) == 7 &&
        !frame.sync_.zoom,"original zoom and zoom2 reach both existing tab groups without omitted attributes");
    require(frame.app_.settings().zoom == 3 && frame.app_.settings().zoom2 == 7 &&
        !frame.app_.settings().zoomSync,"settings read actual primary and secondary values even with the secondary active");
    dispatch(frame,CmdNew); const int secondaryNew = frame.SelectedId();
    require(frame.GroupEditor(1)->send(SCI_GETZOOM) == 7,"new ordinary tab inherits its own group zoom");
    dispatch(frame,CmdZoomIn);
    require(frame.GroupEditor(1)->send(SCI_GETZOOM) == 8 && frame.app_.settings().zoom == 3 &&
        frame.app_.settings().zoom2 == 8,"secondary zoom command does not overwrite primary preference");
    for (const int id : frame.GroupOrder(frame.tabGroups_[1]))
        require(frame.docs_.at(id)->primary()->send(SCI_GETZOOM) == 8,
            "zoom belongs to the view and reaches all ordinary tabs in that group");
    auto layoutSettings = frame.app_.settings(); layoutSettings.fontSize = 14;
    require(frame.app_.setSettings(layoutSettings) && frame.GroupEditor(0)->send(SCI_GETZOOM) == 3 &&
        frame.GroupEditor(1)->send(SCI_GETZOOM) == 8,"unrelated preferences preserve both independent zoom values");
    const auto paged = (root/"paged.txt").u8string();
    require(writeFileAtomic(paged,"paged zoom\n",error),"write paged zoom fixture");
    auto *disk = frame.OpenDiskEditor(paged,false); awaitDiskEditorFrame(*disk);
    require(disk->editor()->send(SCI_GETZOOM) == 8 && disk->views()->secondary()->send(SCI_GETZOOM) == 3,
        "new paged owner and hidden clone inherit their corresponding group zoom");
    dispatch(frame,CmdCloneOtherView);
    require(frame.GroupEditor(0) == disk->views()->secondary() && frame.GroupEditor(0)->send(SCI_GETZOOM) == 3,
        "paged clone inherits its destination view zoom");
    require(writeFileAtomic(config,R"XML(<NotepadPlus><GUIConfigs>
        <GUIConfig name="ScintillaPrimaryView" zoom="4" zoom2="9" zoomSync="yes"/>
        </GUIConfigs></NotepadPlus>)XML",error),"write original synchronized zoom preferences");
    require(frame.importNppConfiguration(config,report,error) && report.omitted.empty(),
        "import synchronized zoom through the graphical configuration path");
    awaitDiskEditorFrame(*disk);
    require(frame.sync_.zoom && frame.GroupEditor(0)->send(SCI_GETZOOM) == 4 &&
        frame.GroupEditor(1)->send(SCI_GETZOOM) == 4 && frame.MenuBar()->IsChecked(CmdSyncZoom),
        "original sync import uses primary zoom for both ordinary and paged groups");
    disk->views()->secondary()->send(SCI_ZOOMIN); awaitDiskEditorFrame(*disk);
    require(frame.GroupEditor(0)->send(SCI_GETZOOM) == 5 && frame.GroupEditor(1)->send(SCI_GETZOOM) == 5 &&
        frame.app_.settings().zoom == 5 && frame.app_.settings().zoom2 == 5,
        "native paged zoom event updates both groups and both persisted zoom values");
    dispatch(frame,CmdSyncZoom); dispatch(frame,CmdZoomIn); awaitDiskEditorFrame(*disk);
    require(!frame.sync_.zoom && frame.GroupEditor(0)->send(SCI_GETZOOM) == 6 &&
        frame.GroupEditor(1)->send(SCI_GETZOOM) == 5,"menu disabling zoom sync keeps the other group independent");
    frame.SelectDocument(secondaryNew);
    require(frame.GroupEditor(1)->send(SCI_GETZOOM) == 5,"switching secondary tabs preserves the group zoom");
    SettingsDialog preferences(&frame,frame.app_.settings(),{});
    auto *primary = dynamic_cast<wxSpinCtrl *>(preferences.FindWindowByName("zoom_primary",&preferences));
    auto *secondary = dynamic_cast<wxSpinCtrl *>(preferences.FindWindowByName("zoom_secondary",&preferences));
    auto *sync = dynamic_cast<wxCheckBox *>(preferences.FindWindowByName("zoom_sync",&preferences));
    require(primary && secondary && sync && primary->GetValue() == 6 && secondary->GetValue() == 5 &&
        !sync->GetValue(),"graphical controls show live values for each view");
    primary->SetValue(2); secondary->SetValue(7);
    require(frame.app_.setSettings(preferences.result()),"graphical zoom values publish through shared settings");
    awaitDiskEditorFrame(*disk);
    require(frame.GroupEditor(0)->send(SCI_GETZOOM) == 2 && frame.GroupEditor(1)->send(SCI_GETZOOM) == 7,
        "graphical zoom settings reach ordinary owner and paged clone");
    const auto invalid = (root/"invalid.xml").u8string();
    require(writeFileAtomic(invalid,R"XML(<NotepadPlus><GUIConfigs>
        <GUIConfig name="ScintillaPrimaryView" zoom="1" zoom2="not-a-number" zoomSync="yes"/>
        </GUIConfigs></NotepadPlus>)XML",error),"write invalid zoom import");
    require(!frame.importNppConfiguration(invalid,report,error) && !frame.sync_.zoom &&
        frame.GroupEditor(0)->send(SCI_GETZOOM) == 2 && frame.GroupEditor(1)->send(SCI_GETZOOM) == 7,
        "malformed secondary zoom cannot partially publish primary zoom or sync");
    require(frame.app_.onCloseRequested(),"persist actual independent group zoom preferences");
    EditorSettings persisted;
    require(loadSettings((root/"state"/"settings.nsp").u8string(),persisted) && persisted.zoom == 2 &&
        persisted.zoom2 == 7 && !persisted.zoomSync,"both zoom values survive a native settings reload");
    }
    {
        MainFrame reopened((root/"state").u8string(),false); reopened.Show();
        require(reopened.GroupEditor(0)->send(SCI_GETZOOM) == 2 && reopened.app_.settings().zoom2 == 7 &&
            !reopened.sync_.zoom,"startup without a restored session uses saved primary zoom and remembers secondary zoom");
        dispatch(reopened,CmdCloneOtherView);
        require(reopened.GroupEditor(1)->send(SCI_GETZOOM) == 7,"first secondary tab after restart uses its saved independent zoom");
    }
    const auto legacyDirectory = root/"legacy-state";
    EditorSettings legacy; legacy.zoom = 2; legacy.zoom2 = 7;
    const auto nativeSettings = (legacyDirectory/"settings.nsp").u8string();
    require(saveSettings(nativeSettings,legacy),"write legacy zoom preference fixture");
    std::ifstream nativeInput(std::filesystem::u8path(nativeSettings),std::ios::binary);
    std::string native((std::istreambuf_iterator<char>(nativeInput)),{});
    nativeInput.close();
    const auto marker = native.find("ExtendedPreferences1\n");
    require(marker != std::string::npos,"find existing native preference extension");
    const auto countBegin = marker+std::string("ExtendedPreferences1\n").size(),countEnd = native.find('\n',countBegin);
    const auto count = std::stoul(native.substr(countBegin,countEnd-countBegin));
    const auto field = native.find("\"zoomSync\" 0\n",countEnd);
    require(field != std::string::npos && count > 0,"find new sync field to reconstruct pre-migration settings");
    native.erase(field,std::string("\"zoomSync\" 0\n").size());
    native.replace(countBegin,countEnd-countBegin,std::to_string(count-1));
    require(writeFileAtomic(nativeSettings,native,error) &&
        writeFileAtomic((legacyDirectory/"window.ini").u8string(),"syncZoom=1\n",error),
        "write prior-version settings with sync stored only in window.ini");
    {
        MainFrame oldSettings(legacyDirectory.u8string(),false); oldSettings.Show();
        require(oldSettings.sync_.zoom && oldSettings.app_.settings().zoomSync,
            "legacy window.ini sync survives introduction of a native sync preference");
    }
    require(saveSettings(nativeSettings,legacy) &&
        writeFileAtomic((legacyDirectory/"window.ini").u8string(),"syncZoom=1\n",error),
        "write explicit native false alongside a stale window setting");
    {
        MainFrame explicitSettings(legacyDirectory.u8string(),false); explicitSettings.Show();
        require(!explicitSettings.sync_.zoom && !explicitSettings.app_.settings().zoomSync,
            "explicit native sync setting takes precedence over stale window.ini");
    }
}

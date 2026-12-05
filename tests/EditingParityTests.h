#pragma once
#include "NppCommands.h"
#include <unicode/calendar.h>
#include <unicode/locid.h>
#include "MenuIndentTests.h"

inline void runEditingParityTests(const std::filesystem::path &root) {
    runMenuIndentTests(root);
    std::fprintf(stderr,"[editing-parity] original line sorting\n");
    const auto sorted = [](std::vector<std::string> input,LineOrder order,bool reverse,const LineSortOptions &options = {}) {
        sortTextLines(input,order,reverse,options); return input;
    };
    require(sorted({"item10","item2","item-3","item-12","item002"},LineOrder::Integer,false) ==
        std::vector<std::string>({"item-12","item-3","item002","item2","item10"}),"integer comparison includes signed numeric chunks and original zero ties");
    require(sorted({"2,5 tail"," ","-10,5","1,25","letters"},LineOrder::DecimalComma,false) ==
        std::vector<std::string>({" ","letters","-10,5","1,25","2,5 tail"}),"comma decimal consumes original admissible prefixes and empty keys first");
    LineSortOptions locale; locale.locale = "en_US"; locale.digitsAsNumbers = true; locale.ignoreDiacritics = true;
    require(sorted({"É10","e2","E1"},LineOrder::Locale,false,locale) ==
        std::vector<std::string>({"E1","e2","É10"}),"locale options honor numeric chunks, accents and case");
    locale.ignoreSymbols = true;
    require(sorted({"b","a-b","ab"},LineOrder::Locale,false,locale) ==
        std::vector<std::string>({"a-b","ab","b"}),"locale punctuation suppression preserves equal-key order");
    LineSortOptions random; random.randomSeed = 123456;
    std::vector<std::string> rows; for (int n = 0;n < 2200;++n) rows.push_back(std::to_string(n));
    const auto shuffled = sorted(rows,LineOrder::Random,false,random);
    require(shuffled != rows && sorted(shuffled,LineOrder::Integer,false) == rows,"random sort preserves every row");
    std::string source,expected; for (const auto &row : rows) source += row+"\n";
    for (const auto &row : shuffled) expected += row+"\n";
    std::string error;
    const auto file = root/"editing-external.txt";
    require(writeFileAtomic(file.u8string(),source,error),"write external shuffle fixture");
    DiskDocument::Progress progress;
    auto document = DiskDocument::open(file.u8string(),(root/"editing-external-cache").u8string(),progress,error);
    DiskTransformRequest request; request.command = CmdSortRandom; request.runBytes = 2048; request.sortOptions = random;
    DiskDocument::Match output;
    require(document && document->transform(request,output,progress,error),"external random sort succeeds across many merge runs");
    std::string content;
    require(document->readText(document->contentStart(),document->size(),1000000,content,progress,error) && content == expected,
        "external merges retain one stable random key per source row");
    require(document->undo(error),"external random sort has one undo"); document->discard();
    std::fprintf(stderr,"[editing-parity] native controls, macros and encoded paged commands\n");
    TestHost host; host.configPath = (root/"editing-state").u8string();
    App app(host); host.observer = &app; app.start();
    host.sci(SCI_SETEOLMODE,SC_EOL_LF);
    auto settings = app.settings(); settings.sortLocale = "en_US"; settings.sortDigitsAsNumbers = true;
    settings.dateTimeFormat = "'日期' yyyy-MM-dd dddd HH:mm:ss tt"; settings.dateTimeReverseOrder = true;
    require(app.setSettings(settings),"apply sort/date preferences");
    EditorSettings restored;
    require(saveSettings((root/"editing-settings").u8string(),settings) && loadSettings((root/"editing-settings").u8string(),restored) &&
        restored.sortLocale == settings.sortLocale && restored.sortDigitsAsNumbers &&
        restored.dateTimeFormat == settings.dateTimeFormat && restored.dateTimeReverseOrder,"sort/date preferences persist");
    const auto originalLocale = icu::Locale::getDefault(); UErrorCode localeStatus = U_ZERO_ERROR;
    icu::Locale::setDefault(icu::Locale::getUS(),localeStatus);
    const auto customDate = editorDateTime(false,true,false,"'stamp' yyyy-MM-dd dddd 'at' HH:mm:ss tt",1796036400000.0);
    require(editorDateTime(false,true,false,"y yy yyyy",1796036400000.0) == "26 26 2026",
        "original one-letter year uses year without century");
    icu::Locale::setDefault(originalLocale,localeStatus);
    require(customDate.find("stamp 2026-11-30") == 0 && customDate.find("Monday") != std::string::npos &&
        customDate.find(" at ") != std::string::npos,"original date tokens include literal quoting, full weekday and AM/PM");
    SettingsDialog dialog(host.parent,settings,{});
    require(dialog.FindWindowByName("排序地区（留空使用系统地区）") && dialog.FindWindowByName("自定义日期格式"),
        "sort and custom date have real graphical controls");
    for (const auto &[id,command] : std::vector<std::pair<int,Command>>{
        {42012,CmdSplitLines},{42013,CmdJoinLines},{42057,CmdBlankAbove},{42058,CmdBlankBelow},
        {42063,CmdSortDecimalCommaAsc},{42064,CmdSortDecimalCommaDesc},{42078,CmdSortRandom},
        {42084,CmdDateTimeShort},{42085,CmdDateTimeLong},{42086,CmdDateTimeCustom},{42100,CmdSortLocaleAsc},{42101,CmdSortLocaleDesc}}) {
        require(nppCommandId(id) == command,"original menu ID routes to corresponding editing command");
        MacroStep step; step.kind = 1; step.message = command;
        require(App::validateMacroSteps({step}),"new editing action is recordable and replayable");
    }
    host.text("3,5\n-\n1,2\n"); const auto before = host.text(); app.onCommand(CmdSortDecimalCommaAsc);
    require(host.text() == before && host.lastAlert.find("第 2 行") != std::string::npos,"invalid decimal line reports index and keeps document");
    host.text("b2\nb10\nb1"); app.onCommand(CmdSortLocaleAsc);
    require(host.text() == "b1\nb2\nb10","ordinary locale command uses configured rules");
    app.onCommand(CmdUndo); require(host.text() == "b2\nb10\nb1","ordinary locale sort undoes once");
    host.text("b2\r\nb1\rb10"); host.sci(SCI_SETSEL,host.sci(SCI_GETLENGTH),0); app.onCommand(CmdSortLocaleAsc);
    require(host.text() == "b1\rb2\r\nb10" && host.sci(SCI_GETANCHOR) > host.sci(SCI_GETCURRENTPOS),
        "locale sort preserves each source row ending and backward selection");
    host.text("B\t10\nA\t2\nC\t1");
    host.sci(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE); host.sci(SCI_SETRECTANGULARSELECTIONANCHOR,2);
    host.sci(SCI_SETRECTANGULARSELECTIONCARET,host.sci(SCI_GETLENGTH)); host.sci(SCI_SETRECTANGULARSELECTIONCARETVIRTUALSPACE,1);
    app.onCommand(CmdSortLocaleAsc);
    require(host.text() == "C\t1\nA\t2\nB\t10" && host.sci(SCI_SELECTIONISRECTANGLE) && host.sci(SCI_GETSELECTIONS) == 3,
        "locale sort uses actual tab-expanded rectangular key columns and keeps rectangle shape");
    host.sci(SCI_SETSELECTIONMODE,SC_SEL_STREAM); host.sci(SCI_CLEARSELECTIONS);
    host.text("z\nb\na"); host.sci(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE);
    host.sci(SCI_SETRECTANGULARSELECTIONANCHOR,0); host.sci(SCI_SETRECTANGULARSELECTIONCARET,4);
    app.onCommand(CmdSortLocaleAsc);
    require(host.text() == "a\nb\nz" && host.sci(SCI_GETSELECTIONS) == 3,
        "zero-width rectangle includes bottom line and sorts complete keys");
    host.sci(SCI_SETSELECTIONMODE,SC_SEL_STREAM); host.sci(SCI_CLEARSELECTIONS);
    wxFrame parent(nullptr,wxID_ANY,"Editing parity"); parent.SetClientSize(900,680); parent.Show();
    const std::string input = "alpha beta gamma delta epsilon\nsecond line\nthird";
    for (const auto *codec : {"UTF-8 BOM","UTF-16 LE","GB18030"}) {
        const auto path = root/(std::string("editing-")+codec+".txt");
        std::string encoded; require(TextEncoding::encode(input,codec,encoded,error) && writeFileAtomic(path.u8string(),encoded,error),"write paged edit fixture");
        DiskEditorFrame frame(&parent,path.u8string(),(root/"editing-paged-cache").u8string(),false,false,0,1,&app);
        frame.Show(); awaitDiskEditorFrame(frame);
        if (frame.document()->encoding() != codec) { frame.reinterpretAs(codec); awaitDiskEditorFrame(frame); }
        const auto raw = [&](const std::string &text,size_t p) {
            std::string bytes; require(encodeDiskFragment(text.substr(0,p),codec,bytes,error),"encode selected offset");
            return frame.document()->contentStart()+bytes.size();
        };
        const auto diskText = [&] {
            std::string text; require(frame.document()->readText(frame.document()->contentStart(),frame.document()->size(),
                1000000,text,progress,error),"read edited paged text"); return text;
        };
        for (const auto command : {CmdSplitLines,CmdJoinLines,CmdBlankAbove,CmdBlankBelow,CmdDateTimeCustom}) {
            host.text(input.c_str()); host.sci(SCI_SETSEL,2,input.size());
            frame.setSelection(raw(input,2),raw(input,input.size())); awaitDiskEditorFrame(frame);
            host.sci(SCI_SETEDGEMODE,EDGE_LINE); host.sci(SCI_SETEDGECOLUMN,10);
            frame.editor()->send(SCI_SETEDGEMODE,EDGE_LINE); frame.editor()->send(SCI_SETEDGECOLUMN,10);
            const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> ordinary =
                [&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); };
            const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> paged =
                [&](unsigned m,uintptr_t w,intptr_t l) { return frame.editor()->send(m,w,l); };
            NativePaste::copyStyles(ordinary,paged);
            const auto ordinaryStart = icu::Calendar::getNow();
            app.onCommand(command);
            const auto ordinaryEnd = icu::Calendar::getNow();
            const auto pagedStart = icu::Calendar::getNow();
            frame.dispatchCommand(command); awaitDiskEditorFrame(frame);
            const auto pagedEnd = icu::Calendar::getNow();
            const auto actualDisk = diskText(),actualOrdinary = host.text();
            if (command == CmdDateTimeCustom) {
                // Both real commands acquire their own current time. Validate
                // complete output for each invocation, including a second rollover.
                const auto dateOutput = [&](const std::string &actual,double first,double last) {
                    const auto from = static_cast<int64_t>(std::min(first,last)/1000);
                    const auto to = static_cast<int64_t>(std::max(first,last)/1000);
                    for (auto second = from;second <= to;++second)
                        if (actual == input.substr(0,2)+editorDateTime(false,true,settings.dateTimeReverseOrder,
                                settings.dateTimeFormat,second*1000.0)) return true;
                    return false;
                };
                require(dateOutput(actualOrdinary,ordinaryStart,ordinaryEnd) &&
                    dateOutput(actualDisk,pagedStart,pagedEnd),
                    "ordinary and encoded paged date commands insert complete text from their invocation time");
            } else {
                if (actualDisk != actualOrdinary) std::fprintf(stderr,
                    "[editing-parity] command=%d encoding=%s ordinary=%s paged=%s\n",
                    int(command),codec,actualOrdinary.c_str(),actualDisk.c_str());
                require(actualDisk == actualOrdinary,"ordinary and encoded paged line commands have identical content");
            }
            const auto state = frame.globalSelections();
            if (command == CmdDateTimeCustom)
                require(host.sci(SCI_GETANCHOR) == actualOrdinary.size() &&
                    host.sci(SCI_GETCURRENTPOS) == actualOrdinary.size() && state.ranges.size() == 1 &&
                    state.ranges[0].anchor == raw(actualDisk,actualDisk.size()) &&
                    state.ranges[0].caret == state.ranges[0].anchor,
                    "date commands collapse the caret after their complete encoded insertion");
            else require(state.ranges.size() == 1 && state.ranges[0].anchor == raw(actualOrdinary,host.sci(SCI_GETANCHOR)) &&
                state.ranges[0].caret == raw(actualOrdinary,host.sci(SCI_GETCURRENTPOS)),"line actions preserve native caret/selection in source-byte coordinates");
            app.onCommand(CmdUndo); frame.dispatchCommand(CmdUndo); awaitDiskEditorFrame(frame);
            require(diskText() == input && host.text() == input,"line/date command is one ordinary/paged undo");
            if (command != CmdDateTimeCustom) {
                host.sci(SCI_SETSEL,2,input.size()); frame.setSelection(raw(input,2),raw(input,input.size()));
                awaitDiskEditorFrame(frame);
                MacroStep action; action.kind = 1; action.message = command;
                require(frame.setMacro({action}),"paged line action macro loads");
                app.onCommand(command); frame.playMacro(); awaitDiskEditorFrame(frame);
                require(frame.macroError().empty() && diskText() == host.text(),"paged line action macro executes same native behavior");
                app.onCommand(CmdUndo); frame.dispatchCommand(CmdUndo); awaitDiskEditorFrame(frame);
                require(diskText() == input,"paged line action macro undoes once");
            }
        }
        const auto word = input.find("second");
        frame.setSelection(raw(input,word),raw(input,word+6)); awaitDiskEditorFrame(frame);
        frame.dispatchCommand(CmdMarkGroup1); awaitDiskEditorFrame(frame);
        frame.setSelection(raw(input,0),raw(input,0)); awaitDiskEditorFrame(frame);
        frame.editor()->send(SCI_ADDSELECTION,input.size(),input.size());
        frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("!")); awaitDiskEditorFrame(frame);
        frame.dispatchCommand(CmdNextGroup1); awaitDiskEditorFrame(frame);
        const auto edited = diskText();
        require(frame.selectionRange().begin == raw(edited,edited.find("second")) &&
            frame.selectionRange().end == raw(edited,edited.find("second")+6),
            "multi-selection edit keeps and remaps unaffected colored marks");
    }
    const auto crossPage = root/"editing-cross-page.txt";
    const std::string wide = "first\n"+std::string(70000,'x')+"\nlast";
    require(writeFileAtomic(crossPage.u8string(),wide,error),"write cross-page join fixture");
    DiskEditorFrame frame(&parent,crossPage.u8string(),(root/"editing-cross-page-cache").u8string(),false,false,0,1,&app);
    awaitDiskEditorFrame(frame); frame.setSelection(0,wide.size()); awaitDiskEditorFrame(frame);
    MacroStep join; join.kind = 1; join.message = CmdJoinLines;
    require(frame.setMacro({join}),"cross-page join macro loads"); frame.playMacro(); awaitDiskEditorFrame(frame);
    content.clear();
    require(frame.macroError().empty() && frame.document()->readText(0,frame.document()->size(),1000000,content,progress,error) &&
        content == "first "+std::string(70000,'x')+" last","join macro reaches selected lines outside displayed page");
    frame.dispatchCommand(CmdUndo); awaitDiskEditorFrame(frame);
    require(frame.document()->readText(0,frame.document()->size(),1000000,content,progress,error) && content == wide,
        "cross-page join macro preserves a complete single undo");
}

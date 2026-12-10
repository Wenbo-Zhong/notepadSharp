#pragma once
#include "SearchResultsPanel.h"
#include <wx/modalhook.h>

inline void runSearchResultLanguageTests(wxWindow *parent,const EditorSettings &settings) {
    intptr_t navigated=-1; std::vector<size_t> replacements;
    SearchResultsPanel panel(parent,[&](const SearchResult &hit) { navigated=hit.start; },
        [&](const auto &rows) { replacements=rows; },[] {},[] {});
    SearchResult first;
    first.doc=1; first.path="/source.txt"; first.label="source.txt"; first.line=3;
    first.start=10; first.end=16; first.snippet="needle and needle"; first.snippetMatchBegin=0; first.snippetMatchEnd=6;
    first.replaceable=true; first.replacement="replacement";
    auto second=first; second.start=21; second.end=27; second.snippetMatchBegin=11; second.snippetMatchEnd=17;
    panel.setResults("搜索：needle",{first,second},true);
    auto *control=panel.resultControl();
    const auto text=[&] {
        std::string value(control->SendMsg(SCI_GETLENGTH)+1,'\0');
        control->SendMsg(SCI_GETTEXT,value.size(),reinterpret_cast<intptr_t>(value.data())); value.pop_back(); return value;
    };
    const auto selected=[&] {
        std::string value(control->SendMsg(SCI_GETSELTEXT)+1,'\0');
        control->SendMsg(SCI_GETSELTEXT,0,reinterpret_cast<intptr_t>(value.data())); value.pop_back(); return value;
    };
    const auto begin=text().find("needle and");
    require(begin!=std::string::npos,"real search results contain a displayed source match");
    control->SendMsg(SCI_SETSEL,begin+6,begin);
    panel.setSettings(settings);
    require(panel.GetLayoutDirection()==wxLayout_RightToLeft && selected()=="needle" &&
        control->SendMsg(SCI_GETANCHOR)>control->SendMsg(SCI_GETCURRENTPOS) &&
        panel.batchCount()==1 && panel.visibleCount()==2 && panel.replacementEnabled(),
        "result language changes preserve reversed match selection, history and replacement preview");
    for (const auto &entry : std::vector<std::pair<const char *,const char *>>{
        {"search_result_caption","Translated results"},{"search_copy_lines","Translated copy lines"},
        {"search_copy_paths","Translated copy paths"},{"search_clear_all","Translated clear results"},
        {"find_in_results_button","Translated nested find"}}) {
        auto *window=panel.FindWindow(entry.first);
        require(window && window->GetLabel()==wxString::FromUTF8(entry.second),
            "actual search-result controls use the original miscellaneous language keys");
    }
    require(text().find("Translated line 3:")!=std::string::npos &&
        text().find("(2 translated hits)")!=std::string::npos,
        "original line prefix and file hit-count placeholders translate without changing snippets");
    wxMenu menu; panel.buildMenu(menu);
    const auto collapse=menu.FindItem("Translated fold all"),expand=menu.FindItem("Translated unfold all");
    require(collapse!=wxNOT_FOUND && expand!=wxNOT_FOUND &&
        menu.FindItem("Translated close results")==wxNOT_FOUND && menu.FindItem("Translated nested find")!=wxNOT_FOUND,
        "the actual result context menu uses original Finder translations");
    wxCommandEvent fold(wxEVT_MENU,collapse); menu.GetEventHandler()->ProcessEvent(fold);
    panel.setSettings(settings);
    require(!control->SendMsg(SCI_GETFOLDEXPANDED,0) && selected()=="needle",
        "reapplying language retains result folding and the selected source match");
    wxCommandEvent unfold(wxEVT_MENU,expand); menu.GetEventHandler()->ProcessEvent(unfold);
    require(control->SendMsg(SCI_GETFOLDEXPANDED,0) && panel.navigateNext(true) && navigated==10,
        "translated unfold and navigation retain the original first source match");
    panel.setSettings(settings);
    require(panel.navigateNext(true) && navigated==21,"result navigation continues to the next original match after language refresh");
    struct PreviewHook final : wxModalDialogHook {
        int count=0,answer=wxID_NO;
        int Enter(wxDialog *dialog) override {
            auto *notice=dynamic_cast<wxMessageDialog *>(dialog);
            require(notice && notice->GetLayoutDirection()==wxLayout_RightToLeft &&
                notice->GetMessage().StartsWith("应用 1 个文件"),"custom replacement preview confirmation retains its file count and actual RTL");
            ++count; return answer;
        }
    } hook;
    wxButton *replace=nullptr;
    for (auto *child : panel.GetChildren()) if (auto *button=dynamic_cast<wxButton *>(child))
        if (button->GetLabel()=="全部替换…") replace=button;
    require(replace!=nullptr,"result preview provides its actual replace-all button");
    const auto click=[&] {
        wxCommandEvent event(wxEVT_BUTTON,replace->GetId()); replace->GetEventHandler()->ProcessEvent(event);
    };
    hook.Register(); click();
    require(hook.count==1 && replacements.empty() && panel.replacementEnabled(),"cancelled preview replacement retains all source results");
    hook.answer=wxID_YES; click(); hook.Unregister();
    require(hook.count==2 && replacements==std::vector<size_t>({0,1}),"approved preview replacement dispatches both original match indices");
    panel.setSettings(EditorSettings{});
    require(panel.GetLayoutDirection()==wxLayout_LeftToRight && selected()=="needle" &&
        panel.FindWindow("search_result_caption")->GetLabel()=="搜索结果" && text().find("    行 3:")!=std::string::npos,
        "switching back restores untranslated result labels, direction and the same selected match");
    panel.setSettings(settings);
    const auto action=[&](wxMenu &menu,const wxString &label) {
        const auto id=menu.FindItem(label);
        require(id!=wxNOT_FOUND,"actual Finder context command exists");
        wxCommandEvent event(wxEVT_MENU,id); menu.GetEventHandler()->ProcessEvent(event);
    };
    const auto clipboard=[&] {
        wxTextDataObject data;
        require(wxTheClipboard->Open(),"actual Finder clipboard opens");
        const bool copied=wxTheClipboard->GetData(data); wxTheClipboard->Close();
        require(copied,"actual Finder clipboard contains text"); return data.GetText();
    };
    {
        wxMenu copy; panel.buildMenu(copy);
        action(copy,"Translated raw copy");
        require(clipboard()=="needle","raw Finder copy preserves only the selected bytes without line expansion");
        action(copy,"Translated copy lines");
        require(clipboard()=="needle and needle\n",
            "Finder copy lines removes translated line metadata and replacement preview, and deduplicates repeated matches");
    }
    std::vector<std::string> opened;
    panel.setOpenPaths([&](const auto &paths) { opened=paths; });
    auto other=first; other.path="/second.txt"; other.label="second.txt"; other.snippet="second needle";
    auto repeated=first; repeated.start=100; repeated.line=10;
    panel.setResults("搜索：paths",{other,first,repeated},false);
    const auto fileHeader=text().find("/source.txt");
    require(fileHeader!=std::string::npos,"actual Finder source header exists");
    control->SendMsg(SCI_SETSEL,fileHeader,fileHeader);
    {
        wxMenu paths; panel.buildMenu(paths); action(paths,"Translated open paths");
        require(opened==std::vector<std::string>({"/source.txt"}),
            "a caret on one file header opens only that source path");
        action(paths,"Translated copy paths");
        require(clipboard()=="/source.txt\n","Finder copy paths uses the same selected file header and one native line ending");
        control->SendMsg(SCI_SETSEL,0,0); opened.clear(); action(paths,"Translated open paths");
        require(opened.empty(),"a caret on the search header does not implicitly open all paths");
        control->SendMsg(SCI_SETSEL,control->SendMsg(SCI_GETLENGTH),0);
        action(paths,"Translated open paths");
        require(opened==std::vector<std::string>({"/second.txt","/source.txt"}),
            "reverse selection deduplicates source paths across history in displayed order");
        action(paths,"Translated copy paths");
        require(clipboard()=="/second.txt\n/source.txt\n","copied paths preserve displayed order rather than sorting names");
        action(paths,"Translated select all");
        require(control->SendMsg(SCI_GETSELECTIONSTART)==0 &&
            control->SendMsg(SCI_GETSELECTIONEND)==control->SendMsg(SCI_GETLENGTH),
            "the original select-all context action selects the complete result history");
    }
    int saved=0; bool accepted=false;
    panel.setPreferencesHandler([&](bool,bool) { ++saved; return accepted; });
    {
        wxMenu preference; panel.buildMenu(preference);
        const auto wrap=preference.FindItem("Translated wrap"),purge=preference.FindItem("Translated purge");
        require(wrap!=wxNOT_FOUND && purge!=wxNOT_FOUND && preference.IsEnabled(purge) &&
            !preference.IsChecked(wrap) && !preference.IsChecked(purge),
            "primary Finder exposes unchecked persistent wrap and purge options");
        action(preference,"Translated wrap");
        require(saved==1 && control->SendMsg(SCI_GETWRAPMODE)==SC_WRAP_NONE,
            "failed preference publication preserves the current native wrap mode");
        accepted=true; action(preference,"Translated wrap"); action(preference,"Translated purge");
        require(saved==3 && control->SendMsg(SCI_GETWRAPMODE)==SC_WRAP_WORD,
            "approved primary Finder preferences update the actual native control");
        panel.setResults("搜索：purged",{first},false);
        require(panel.batchCount()==1,"enabled primary purge discards previous search history on the next search");
        wxMenu checked; panel.buildMenu(checked);
        require(checked.IsChecked(checked.FindItem("Translated wrap")) && checked.IsChecked(checked.FindItem("Translated purge")),
            "rebuilt context menu reflects the accepted Finder preferences");
        action(checked,"Translated clear results");
        require(panel.batchCount()==0 && control->SendMsg(SCI_GETLENGTH)==0,
            "primary Finder clear releases all batches and the native result text");
    }
    bool closed=false;
    SearchResultsPanel independent(parent,[](const auto &) {},[](const auto &) {},[] {},[&] { closed=true; });
    independent.setVolatile(true); independent.setSettings(settings);
    independent.setResults("搜索：independent",{first},false);
    independent.setPreferencesHandler([&](bool,bool) { ++saved; return true; });
    {
        wxMenu temporary; independent.buildMenu(temporary);
        require(!temporary.IsEnabled(temporary.FindItem("Translated clear results")) &&
            !temporary.IsEnabled(temporary.FindItem("Translated purge")) &&
            temporary.FindItem("Translated close results")!=wxNOT_FOUND &&
            !independent.FindWindow("search_clear_all")->IsEnabled(),
            "independent Finder disables clear and purge while providing its original close action");
        action(temporary,"Translated clear results"); action(temporary,"Translated purge");
        require(independent.batchCount()==1 && saved==3,"disabled independent Finder actions cannot clear data or publish global preferences");
        action(temporary,"Translated wrap");
        independent.setSettings(settings);
        require(independent.resultControl()->SendMsg(SCI_GETWRAPMODE)==SC_WRAP_WORD && saved==3,
            "independent wrap stays local and survives global language reconfiguration");
        action(temporary,"Translated close results");
        require(closed && independent.batchCount()==1,"independent close dispatches its window callback without deleting a history batch");
    }
}

#pragma once
#include <wx/aui/auibook.h>
#include <map>
#include <vector>

template<class Editor>
std::vector<int> documentTabOrder(wxAuiNotebook &notebook,const std::map<int,Editor *> &editors) {
    std::vector<int> ids;
    // GetPage() follows creation order, not the order of a dragged tab.
    if(auto *tabs=notebook.GetActiveTabCtrl())
        for(const auto &page:tabs->GetPages())
            for(const auto &[id,editor]:editors) if(page.window==editor) ids.push_back(id);
    return ids;
}

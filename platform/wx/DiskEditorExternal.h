#pragma once

inline void DiskEditorFrame::activateExternalReload() {
    if (!deferredExternalReload_ || !application_ || busy() || shutdownPrepared_ || !document_) return;
    deferredExternalReload_ = false;
    markExternalUnsynchronized();
    reloadSource(true,application_->settings().fileReloadGoEnd,editor_);
}

inline void DiskEditorFrame::pollExternalChanges(bool visible,EditorBridge *postReloadView) {
    if (!application_ || following_ || busy() || refreshingViews_ || shutdownPrepared_ ||
        pollingExternal_ || !document_ || path().empty() || recording_ || playing_ || application_->macroRecording() ||
        application_->macroPlaying()) return;
    if (deferredExternalReload_ && visible) { activateExternalReload(); return; }
    const auto settings = application_->settings();
    if (!settings.fileDetectionScope || (settings.fileDetectionScope == 2 && !visible)) return;
    const auto current = FileStamp::read(path());
    if (!observedSourceKnown_) { observedSource_ = current; observedSourceKnown_ = true; return; }
    if (observedSource_ == current) return;
    // Consume the observed version before entering a modal dialog.
    observedSource_ = current;
    pollingExternal_ = true;
    struct Guard { bool &flag; ~Guard() { flag = false; } } guard{pollingExternal_};
    if (!current.exists) {
        deferredExternalReload_ = false;
        markExternalUnsynchronized();
        if (!application_->approveExternalFileRetention(path())) discardAndClose();
        return;
    }
    const bool dirty = hasUnsavedChanges();
    const bool reload = application_->approveExternalReload(path(),dirty);
    if (reload && settings.fileAutoReload && !dirty && !visible) {
        deferredExternalReload_ = true; return;
    }
    markExternalUnsynchronized();
    if (reload) reloadSource(true,settings.fileReloadGoEnd && visible,postReloadView);
}

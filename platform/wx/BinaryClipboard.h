#pragma once
#include "NativePaste.h"
#include <cstring>
#include <limits>

namespace BinaryClipboard {
inline wxDataFormat lengthFormat() { return wxDataFormat("Notepad++ Binary Length"); }
inline wxDataFormat rawFormat() {
#ifdef __WXMSW__
    return wxDataFormat(wxDF_TEXT); // Actual CF_TEXT, not CF_UNICODETEXT.
#else
    return wxDataFormat("NotepadPlusPlus.BinaryText");
#endif
}
inline bool write(const std::string &bytes,std::string &error) {
    error.clear();
    if (bytes.size() > UINT32_MAX) { error = "二进制内容超过原版 32 位剪贴板长度。"; return false; }
    const uint32_t length = static_cast<uint32_t>(bytes.size());
    const unsigned char encoded[4] = {static_cast<unsigned char>(length),static_cast<unsigned char>(length>>8),
        static_cast<unsigned char>(length>>16),static_cast<unsigned char>(length>>24)};
    auto *data = new wxDataObjectComposite;
    auto *raw = new wxCustomDataObject(rawFormat());
    raw->SetData(bytes.size()+1,bytes.c_str()); data->Add(raw,true);
    auto *size = new wxCustomDataObject(lengthFormat());
    size->SetData(sizeof(encoded),encoded); data->Add(size);
#ifndef __WXMSW__
    // Other systems have no CF_TEXT. Offer a conventional text representation
    // alongside the exact bytes and the original little-endian length format.
    data->Add(new wxTextDataObject(wxString::FromUTF8(bytes.c_str())));
#endif
    NativePaste::addBinaryFormat(*data,bytes);
    wxTheClipboard->UsePrimarySelection(false);
    if (!wxTheClipboard->Open()) { delete data; error = "无法打开系统剪贴板。"; return false; }
    const bool ok = wxTheClipboard->SetData(data);
    wxTheClipboard->Close();
    if (!ok) error = "写入二进制剪贴板失败，文档保留。";
    return ok;
}
inline bool read(std::string &bytes,uint64_t budget,std::string &error) {
    error.clear();
    wxTheClipboard->UsePrimarySelection(false);
    if (!wxTheClipboard->Open()) { error = "无法打开系统剪贴板。"; return false; }
    struct Close { ~Close() { wxTheClipboard->Close(); } } close;
    if (!wxTheClipboard->IsSupported(lengthFormat()) && wxTheClipboard->IsSupported(NativePaste::binaryFormat())) {
        wxCustomDataObject binary(NativePaste::binaryFormat());
        if (!wxTheClipboard->GetData(binary)) { error = "无法读取二进制剪贴板。"; return false; }
        if (binary.GetSize() > budget) { error = "二进制内容超过选区文本资源限额，文档保留。"; return false; }
        bytes.assign(binary.GetSize() ? static_cast<const char *>(binary.GetData()) : "",binary.GetSize());
        return true;
    }
    if (!wxTheClipboard->IsSupported(rawFormat())) {
#ifdef __WXMSW__
        return false;
#else
        // Plain text without a length marker follows the original NUL-terminated fallback.
        if (!NativePaste::clipboardText(bytes)) return false;
        bytes.resize(bytes.find('\0') == std::string::npos ? bytes.size() : bytes.find('\0'));
        if (bytes.size() <= budget) return true;
        error = "二进制内容超过选区文本资源限额，文档保留。"; return false;
#endif
    }
#ifdef __WXMSW__
    // wxMSW derives CF_TEXT's length from strlen, truncating embedded NULs.
    // Read both native formats while holding the same clipboard lock.
    if (wxTheClipboard->IsSupported(lengthFormat())) {
        if (!::OpenClipboard(nullptr)) { error = "无法打开系统剪贴板。"; return false; }
        struct NativeClose { ~NativeClose() { ::CloseClipboard(); } } nativeClose;
        struct LockedData {
            HGLOBAL handle;
            const void *data;
            explicit LockedData(UINT format) : handle(::GetClipboardData(format)),
                data(handle ? ::GlobalLock(handle) : nullptr) {}
            ~LockedData() { if (data) ::GlobalUnlock(handle); }
        };
        const LockedData marker(lengthFormat().GetFormatId());
        if (!marker.data || ::GlobalSize(marker.handle) != 4) {
            error = "原版二进制剪贴板长度无效，文档保留。"; return false;
        }
        const auto *p = static_cast<const unsigned char *>(marker.data);
        const auto length = uint32_t(p[0]) | uint32_t(p[1])<<8 | uint32_t(p[2])<<16 | uint32_t(p[3])<<24;
        if (length > budget) { error = "二进制内容超过选区文本资源限额，文档保留。"; return false; }
        const LockedData payload(CF_TEXT);
        if (!payload.data || length > ::GlobalSize(payload.handle)) {
            error = "二进制剪贴板长度超出数据范围，文档保留。"; return false;
        }
        bytes.assign(static_cast<const char *>(payload.data),length);
        return true;
    }
#endif
    wxCustomDataObject raw(rawFormat());
    if (!wxTheClipboard->GetData(raw)) { error = "无法读取二进制剪贴板。"; return false; }
    size_t length = raw.GetSize();
    if (wxTheClipboard->IsSupported(lengthFormat())) {
        wxCustomDataObject size(lengthFormat());
        if (!wxTheClipboard->GetData(size) || size.GetSize() != 4) {
            error = "原版二进制剪贴板长度无效，文档保留。"; return false;
        }
        const auto *p = static_cast<const unsigned char *>(size.GetData());
        length = uint32_t(p[0]) | uint32_t(p[1])<<8 | uint32_t(p[2])<<16 | uint32_t(p[3])<<24;
        if (length > raw.GetSize()) { error = "二进制剪贴板长度超出数据范围，文档保留。"; return false; }
    } else if (length) {
        const auto *p = static_cast<const char *>(raw.GetData());
        if (const auto *end = static_cast<const char *>(std::memchr(p,0,length))) length = end-p;
    }
    if (length > budget) { error = "二进制内容超过选区文本资源限额，文档保留。"; return false; }
    bytes.assign(length ? static_cast<const char *>(raw.GetData()) : "",length);
    return true;
}
}

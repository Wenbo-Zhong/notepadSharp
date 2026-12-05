#pragma once
#include "DocumentTools.h"
#include "DocumentJavascript.h"
#include "AtomicFile.h"
#include "pugixml.hpp"
#include <wx/wx.h>
#include <wx/bmpbndl.h>
#include <wx/fs_mem.h>
#include <wx/mstream.h>
#include <filesystem>
#include <map>
#include <set>
#include <sstream>

class MarkdownImages {
    std::vector<wxString> files_;
    std::map<std::string,std::string> exported_;
    size_t bytes_ = 0;
    static std::pair<unsigned,unsigned> imageSize(const std::string &data) {
        auto byte = [&](size_t i) { return static_cast<unsigned char>(data[i]); };
        auto be32 = [&](size_t i) { return (byte(i)<<24)|(byte(i+1)<<16)|(byte(i+2)<<8)|byte(i+3); };
        if (data.size() >= 24 && data.compare(0,8,"\x89PNG\r\n\x1a\n",8) == 0) return {be32(16),be32(20)};
        if (data.size() >= 10 && (data.compare(0,6,"GIF87a") == 0 || data.compare(0,6,"GIF89a") == 0))
            return {byte(6)|(byte(7)<<8),byte(8)|(byte(9)<<8)};
        if (data.size() >= 4 && byte(0) == 0xff && byte(1) == 0xd8) {
            size_t pos = 2;
            while (pos+4 <= data.size()) {
                if (byte(pos++) != 0xff) return {};
                while (pos < data.size() && byte(pos) == 0xff) ++pos;
                if (pos >= data.size()) return {};
                unsigned marker = byte(pos++);
                if (marker == 0xda || marker == 0xd9) return {};
                if (marker == 0x01 || (marker >= 0xd0 && marker <= 0xd7)) continue;
                unsigned size = (byte(pos)<<8)|byte(pos+1);
                if (size < 2 || size > data.size()-pos) return {};
                if (((marker >= 0xc0 && marker <= 0xc3) || (marker >= 0xc5 && marker <= 0xc7) ||
                     (marker >= 0xc9 && marker <= 0xcb) || (marker >= 0xcd && marker <= 0xcf)) && size >= 8)
                    return {(byte(pos+5)<<8)|byte(pos+6),(byte(pos+3)<<8)|byte(pos+4)};
                pos += size;
            }
        }
        return {};
    }
    std::string publish(const wxImage &image,const std::string &alternate,const std::string &svg = {}) {
        wxMemoryOutputStream stream;
        if (!image.IsOk() || !image.SaveFile(stream,wxBITMAP_TYPE_PNG)) return DocumentTools::escapeHtml(alternate);
        if (stream.GetSize() > 4*1024*1024 || stream.GetSize() > 8*1024*1024-bytes_)
            throw std::runtime_error("单张预览图片超过 4 MiB 或图片总量超过 8 MiB。");
        std::string png(stream.GetSize(),'\0'); stream.CopyTo(png.data(),png.size()); bytes_ += png.size();
        const auto name = wxString::Format("nspreview-%p-%zu.png",this,files_.size());
        wxMemoryFSHandler::AddFileWithMimeType(name,png.data(),png.size(),"image/png"); files_.push_back(name);
        const std::string url = "memory:"+std::string(name.utf8_string());
        std::string encoded,error;
        if (!DocumentTools::transform(DocumentTools::Operation::Base64Encode,svg.empty() ? png : svg,4,encoded,error))
            throw std::runtime_error(error);
        exported_[url] = std::string("data:image/")+(svg.empty() ? "png" : "svg+xml")+";base64,"+encoded;
        const int width = std::min(760,image.GetWidth()), height = std::max(1,image.GetHeight()*width/image.GetWidth());
        return "<img src=\""+url+"\" alt=\""+DocumentTools::escapeHtml(alternate)+"\" width=\""+
            std::to_string(width)+"\" height=\""+std::to_string(height)+"\">";
    }
public:
    MarkdownImages() {
        static bool initialized = false;
        if (!initialized) {
            wxFileSystem::AddHandler(new wxMemoryFSHandler);
            wxInitAllImageHandlers(); initialized = true;
        }
    }
    ~MarkdownImages() { clear(); }
    MarkdownImages(const MarkdownImages &) = delete;
    MarkdownImages &operator=(const MarkdownImages &) = delete;
    MarkdownImages &operator=(MarkdownImages &&other) noexcept {
        if (this != &other) {
            clear(); files_.swap(other.files_); exported_.swap(other.exported_); std::swap(bytes_,other.bytes_);
        }
        return *this;
    }
    void clear() { for (const auto &name : files_) wxMemoryFSHandler::RemoveFile(name); files_.clear(); exported_.clear(); bytes_ = 0; }
    bool allows(const wxString &url) const {
        for (const auto &name : files_) if (url == "memory:"+name) return true;
        return false;
    }
    std::string local(const std::string &url,const std::string &alternate,const std::string &directory) {
        const auto alt = DocumentTools::escapeHtml(alternate.empty() ? "[图片]" : alternate);
        if (url.compare(0,7,"http://") == 0 || url.compare(0,8,"https://") == 0)
            return "<a href=\""+DocumentTools::escapeHtml(url)+"\">"+alt+"（打开远程图片）</a>";
        if (url.find(':') != std::string::npos || url.empty() || directory.empty()) return alt;
        std::string decoded,error;
        if (!DocumentTools::transform(DocumentTools::Operation::UrlDecode,url,4,decoded,error) || decoded.find('\0') != std::string::npos)
            return alt;
        auto path = std::filesystem::u8path(decoded);
        if (path.is_relative()) path = std::filesystem::u8path(directory)/path;
        std::string data;
        if (!readFileBounded(path.u8string(),4*1024*1024,data,error)) return alt+"（图片不可读或超过 4 MiB）";
        const auto size = imageSize(data);
        if (!size.first || !size.second || size.first > 16384 || size.second > 16384 ||
            uint64_t(size.first)*size.second > 16*1024*1024) return alt+"（支持 PNG/JPEG/GIF，最多 1600 万像素）";
        wxMemoryInputStream stream(data.data(),data.size()); wxImage image(stream);
        return publish(image,alternate);
    }
    std::string math(const std::string &tex,bool display,const ResourceLimits &limits = {}) {
        std::string svg,error;
        if (!DocumentJavascript::math(tex,display,svg,error,limits)) return "<code>"+DocumentTools::escapeHtml(tex)+"</code>";
        pugi::xml_document xml;
        if (!xml.load_string(svg.c_str())) return DocumentTools::escapeHtml(tex);
        const auto root = xml.child("svg");
        const int width = root.attribute("width").as_int(), height = root.attribute("height").as_int();
        if (width < 1 || height < 1 || width > 16384 || height > 16384 || int64_t(width)*height > 16*1024*1024)
            return DocumentTools::escapeHtml(tex);
        const auto bitmap = wxBitmapBundle::FromSVG(svg.c_str(),wxSize(width,height)).GetBitmap(wxSize(width,height));
        if (!bitmap.IsOk()) return DocumentTools::escapeHtml(tex);
        const auto image = publish(bitmap.ConvertToImage(),tex,svg);
        return display ? "<br>"+image+"<br>" : image;
    }
    std::string exportHtml(std::string html) const {
        for (const auto &[url,data] : exported_) {
            const std::string from = "src=\""+url+"\"", to = "src=\""+data+"\"";
            size_t pos = 0;
            while ((pos = html.find(from,pos)) != std::string::npos) { html.replace(pos,from.size(),to); pos += to.size(); }
        }
        return html;
    }
    size_t count() const { return files_.size(); }
};

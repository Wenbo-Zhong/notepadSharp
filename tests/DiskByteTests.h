#pragma once
#include "DiskBytes.h"

inline void runDiskByteTests(const fs::path &root) {
    std::string error; DiskBytePattern pattern,unchanged{"keep","mask"};
    require(parseDiskBytePattern("DE AD ?? A? ?F",true,"UTF-8",true,pattern,error) &&
        pattern.bytes == std::string("\xde\xad\x00\xa0\x0f",5) &&
        pattern.masks == std::string("\xff\xff\x00\xf0\x0f",5),"hex byte/nibble wildcard parsing");
    for (const auto &bad : {"A ?","1","GG","? "}) {
        require(!parseDiskBytePattern(bad,true,"UTF-8",true,unchanged,error) &&
            unchanged.bytes == "keep" && unchanged.masks == "mask","invalid parsing retains output");
    }
    require(!parseDiskBytePattern("??",true,"UTF-8",false,unchanged,error),"replacement forbids wildcard");
    require(parseDiskBytePattern("",true,"UTF-8",false,pattern,error) && pattern.bytes.empty(),"empty replacement deletes");
    require(parseDiskBytePattern("中😀",false,"UTF-16 LE",true,pattern,error) &&
        pattern.bytes == std::string("\x2d\x4e\x3d\xd8\x00\xde",6),"text pattern excludes BOM");

    DiskDocument::Progress progress;
    const auto path = root/"byte-search.bin";
    std::mt19937 random(82);
    std::string source(160000,0);
    for (auto &c : source) c = static_cast<char>(random()%256);
    source.replace(65534,5,std::string("\xde\xad\x00\xaf\xff",5));
    source.replace(131070,5,std::string("\xde\xad\x80\xa0\x0f",5));
    write(path,source);
    auto doc = DiskDocument::open(path.u8string(),(root/"byte-cache").u8string(),progress,error);
    require(!!doc,error);
    require(parseDiskBytePattern("DE AD ?? A? ?F",true,"UTF-8",true,pattern,error),error);
    DiskByteOptions options; options.wrap = false;
    DiskDocument::SearchResult result;
    require(searchDiskBytes(*doc,pattern,options,0,true,result,progress,error) &&
        result.count == 2 && result.matches[0].begin == 65534 && result.matches[1].begin == 131070,
        "masked scan spans two raw page boundaries and NUL");
    options.backwards = true;
    require(searchDiskBytes(*doc,pattern,options,source.size(),false,result,progress,error) &&
        result.match.begin == 131070,"reverse masked scan returns nearest complete match");
    require(searchDiskBytes(*doc,pattern,options,131074,false,result,progress,error) &&
        result.match.begin == 65534,"reverse start excludes incomplete match");
    options.wrap = true;
    require(searchDiskBytes(*doc,pattern,options,0,false,result,progress,error) &&
        result.wrapped && result.match.begin == 131070,"reverse wrap");
    options.backwards = false;
    require(searchDiskBytes(*doc,pattern,options,source.size(),false,result,progress,error) &&
        result.wrapped && result.match.begin == 65534,"forward wrap");
    options.begin = 65535; options.end = 131075;
    require(searchDiskBytes(*doc,pattern,options,0,true,result,progress,error) && result.count == 1 &&
        result.match.begin == 131070,"selection scope rejects partial first match");
    options.begin = 65534; options.end = 65539;
    require(searchDiskBytes(*doc,pattern,options,65536,false,result,progress,error) &&
        result.wrapped && result.match.begin == 65534,"forward wrapped match may cross the caret");
    options.backwards = true;
    require(searchDiskBytes(*doc,pattern,options,65536,false,result,progress,error) &&
        result.wrapped && result.match.begin == 65534,"backward wrapped match may cross the caret");
    options = {}; options.resultLimit = 1;
    require(searchDiskBytes(*doc,pattern,options,0,true,result,progress,error) && result.count == 2 &&
        result.limited && result.matches.size() == 1,"result budget retains complete count");
    options.resultLimit = 0;
    require(searchDiskBytes(*doc,pattern,options,0,true,result,progress,error) && result.count == 2 &&
        !result.limited && result.matches.empty(),"count uses no result list");
    uint64_t count = 73; const auto version = doc->version();
    options.replaceLimit = 1;
    require(!replaceDiskBytes(*doc,pattern,"new",options,nullptr,count,progress,error) &&
        doc->version() == version && count == 73 && all(*doc) == source,"replacement limit refuses partial publication");
    options.replaceLimit = 10; options.growthLimit = 0;
    require(!replaceDiskBytes(*doc,pattern,std::string(20,'x'),options,nullptr,count,progress,error) &&
        doc->version() == version && count == 73,"growth budget is atomic");
    options.growthLimit = 100;
    require(replaceDiskBytes(*doc,pattern,std::string("\x00Z",2),options,nullptr,count,progress,error) && count == 2,error);
    auto expected = source;
    expected.replace(131070,5,std::string("\x00Z",2)); expected.replace(65534,5,std::string("\x00Z",2));
    require(all(*doc) == expected && doc->undo(error) && all(*doc) == source,"byte replacement and undo retain raw encoding/BOM");
    const DiskDocument::Match only{65534,65539};
    require(replaceDiskBytes(*doc,pattern,"",options,&only,count,progress,error) && count == 1,error);
    expected = source; expected.erase(65534,5);
    require(all(*doc) == expected,"replace-one deletes only exact matched bytes");
    const auto manifest = doc->manifest(); doc.reset();
    doc = DiskDocument::recover(manifest,error);
    require(!!doc && all(*doc) == expected,"binary replacement recovery retains all bytes");
    progress.cancel = true;
    result.match.begin = 812; count = 991;
    const auto recoveredVersion = doc->version();
    require(!searchDiskBytes(*doc,pattern,options,0,true,result,progress,error) && result.match.begin == 812 &&
        !replaceDiskBytes(*doc,pattern,"x",options,nullptr,count,progress,error) &&
        count == 991 && doc->version() == recoveredVersion,"cancelled byte operations preserve outputs and document");
    progress.cancel = false;
    doc->discard();

    // Exercise carry bytes in both orientations with a long masked pattern.
    source.assign(160000,static_cast<char>(0x11));
    pattern.bytes.assign(137,static_cast<char>(0x5a));
    pattern.masks.assign(137,static_cast<char>(0xff));
    for (size_t j = 3;j < pattern.bytes.size();j += 7) pattern.masks[j] = static_cast<char>(0xf0);
    const uint64_t boundaries[] = {65530,94458,131063};
    for (auto at : boundaries) source.replace(at,pattern.bytes.size(),pattern.bytes);
    write(path,source); doc = DiskDocument::open(path.u8string(),(root/"byte-boundary-cache").u8string(),progress,error);
    require(!!doc,error);
    options = {};
    require(searchDiskBytes(*doc,pattern,options,0,true,result,progress,error) && result.count == 3,
        "long masked matches cross forward and reversed chunk boundaries");
    options.backwards = true; options.wrap = false;
    auto start = uint64_t(source.size());
    for (int j = 2;j >= 0;--j) {
        require(searchDiskBytes(*doc,pattern,options,start,false,result,progress,error) &&
            result.match.begin == boundaries[j],"reverse carry preserves complete long pattern");
        start = result.match.begin;
    }
    doc->discard();

    // Independently brute-force every byte mask against both scan directions.
    for (unsigned iteration = 0;iteration < 70;++iteration) {
        source.resize(400+iteration);
        for (auto &c : source) c = static_cast<char>(random()%16);
        pattern.bytes.resize(1+random()%19); pattern.masks.resize(pattern.bytes.size());
        for (size_t i = 0;i < pattern.bytes.size();++i) {
            pattern.bytes[i] = static_cast<char>(random()%16);
            pattern.masks[i] = static_cast<char>(std::array<unsigned,4>{0,0xf0,0x0f,0xff}[random()%4]);
        }
        write(path,source); doc = DiskDocument::open(path.u8string(),(root/"byte-random-cache").u8string(),progress,error);
        require(!!doc,error);
        std::vector<uint64_t> hits;
        for (size_t i = 0;i+pattern.bytes.size() <= source.size();++i) {
            bool match = true;
            for (size_t j = 0;j < pattern.bytes.size();++j)
                match &= ((static_cast<unsigned char>(source[i+j])^static_cast<unsigned char>(pattern.bytes[j]))&
                    static_cast<unsigned char>(pattern.masks[j])) == 0;
            if (match) hits.push_back(i);
        }
        options = {}; options.wrap = false;
        for (auto start : {uint64_t(0),uint64_t(35),uint64_t(source.size())}) for (bool backwards : {false,true}) {
            options.backwards = backwards;
            require(searchDiskBytes(*doc,pattern,options,start,false,result,progress,error),error);
            uint64_t wanted = UINT64_MAX;
            for (auto hit : hits) if (backwards ? hit+pattern.bytes.size() <= start : hit >= start) {
                wanted = hit; if (!backwards) break;
            }
            require(result.found == (wanted != UINT64_MAX) && (!result.found || result.match.begin == wanted),
                "masked Horspool scan matches independent brute-force direction and range");
        }
        doc->discard();
    }
}

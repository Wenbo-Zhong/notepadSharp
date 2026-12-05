#pragma once
#include "StreamArtifacts.h"
#include "DocumentTools.h"
#include <thread>

inline void runStreamArtifactsTests(const std::filesystem::path &root) {
    using Hash = StreamArtifacts::Hash;
    DiskDocument::Progress progress;
    std::string error,result;
    std::string binary;
    for (int repeat = 0;repeat < 769;++repeat)
        for (int byte = 0;byte < 256;++byte) binary += static_cast<char>(byte);
    binary.append("\0END\xff",5);
    const auto source = root/"raw-hashes.bin";
    write(source,binary);
    // Independent Python hashlib/zlib vectors, with all byte values and three chunk crossings.
    for (const auto &[algorithm,expected] : std::vector<std::pair<Hash,std::string>>{
        {Hash::Md5,"e9b23221dc2f9457cf3e1643fc854efb"},
        {Hash::Sha1,"5d17e2f0884c3adb4ee7b95e22b26eeb2da85d61"},
        {Hash::Sha256,"420a88c3d507ae6f29f7996914576a41202ec5ea8d6a61a5d2a004cf0f8fac6b"},
        {Hash::Sha512,"4cbf17d7b848ca498781a9cd59bd9db266aa6739a8952f10698302f2344951de52f3fa35a63f849b846e183a3023503602256599a3f005fc59fdef0c44202bfe"},
        {Hash::Sha3,"862faf7d42183f1304637f88236b08e127bab41fd058951baa96e08383dd1b3e"},
        {Hash::Crc32,"806a45b9"}}) {
        require(StreamArtifacts::hashFile(source.u8string(),algorithm,progress,result,error) &&
            result == expected && progress.bytes == binary.size(),
            (std::string("streamed ")+StreamArtifacts::hashName(algorithm)+" differs from independent binary vector: "+result+" "+error).c_str());
        size_t maximum = 0;
        require(StreamArtifacts::hash([&](uint64_t pos,size_t count,std::string &bytes,std::string &) {
            maximum = std::max(maximum,count); bytes = binary.substr(static_cast<size_t>(pos),count); return true;
        },binary.size(),algorithm,progress,result,error) && result == expected && maximum <= 65536,
            "reader hashes raw bytes with bounded chunks");
    }
    result = "unchanged"; progress.cancel = true;
    require(!StreamArtifacts::hashFile(source.u8string(),Hash::Sha256,progress,result,error) &&
        result == "unchanged" && !error.empty(),"pre-cancelled hash never publishes output");
    progress.cancel = false;
    require(!StreamArtifacts::hash([&](uint64_t pos,size_t count,std::string &bytes,std::string &) {
        bytes = binary.substr(static_cast<size_t>(pos),count); progress.cancel = true; return true;
    },binary.size(),Hash::Sha3,progress,result,error) && result == "unchanged" &&
        progress.bytes == 65536,"hash cancellation across chunks leaves output unchanged");
    progress.cancel = false;
    require(!StreamArtifacts::hash([](uint64_t,size_t,std::string &bytes,std::string &) {
        bytes = "short"; return true;
    },100,Hash::Sha256,progress,result,error) && result == "unchanged" && !error.empty(),
        "short reader fails explicitly");
    require(!StreamArtifacts::hashFile(root.u8string(),Hash::Md5,progress,result,error),
        "directory cannot be hashed as an empty file");
    write(root/"hash-empty",{});
    require(StreamArtifacts::hashFile((root/"hash-empty").u8string(),Hash::Sha256,progress,result,error) &&
        result == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","empty raw file has standard SHA256");
    for (const auto &[length,expected] : std::vector<std::pair<size_t,std::string>>{
        {0,"cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e"},
        {111,"fa9121c7b32b9e01733d034cfc78cbf67f926c7ed83e82200ef86818196921760b4beff48404df811b953828274461673c68d04e297b0eb7b2b4d60fc6b566a2"},
        {112,"c01d080efd492776a1c43bd23dd99d0a2e626d481e16782e75d54c2503b5dc32bd05f0f1ba33e568b88fd2d970929b719ecbb152f58f130a407c8830604b70ca"},
        {128,"b73d1929aa615934e61a871596b3f3b33359f42b8175602e89f7e06e5f658a243667807ed300314b95cacdd579f3e33abdfbe351909519a846d465c59582f321"},
        {129,"4f681e0bd53cda4b5a2041cc8a06f2eabde44fb16c951fbd5b87702f07aeab611565b19c47fde30587177ebb852e3971bbd8d3fd30da18d71037dfbd98420429"},
        {1000000,"e718483d0ce769644e2e42c7bc15b4638e1f98b13b2044285632a803afa973ebde0ff244877ea60a4cb0432ce577c31beb009c5c2c49aa2e4eadb217ad8cc09b"}}) {
        require(DocumentTools::transform(DocumentTools::Operation::Sha512,std::string(length,'a'),4,result,error) &&
            result == expected,"SHA512 matches independent padding and million-byte vectors");
    }

    const std::string unicode = "draft\r\n中😀";
    std::string encoded;
    require(TextEncoding::encode(unicode,"UTF-16 LE",encoded,error),"encode independent BOM hash fixture");
    write(root/"encoded-hash",encoded);
    auto document = DiskDocument::open((root/"encoded-hash").u8string(),(root/"hash-cache").u8string(),progress,error);
    require(!!document,error);
    auto reader = [&](uint64_t pos,size_t count,std::string &bytes,std::string &e) { return document->read(pos,count,bytes,e); };
    require(StreamArtifacts::hash(reader,document->size(),Hash::Sha256,progress,result,error) &&
        result == "f50bf3d14a35edb83ef43fc48fe3ea79eaf6d601cbd74d0ff13d3d59e9dd7892",
        "disk-document hash retains UTF16 BOM and original encoded bytes");
    auto snapshot = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
    std::string displayed;
    require(snapshot && snapshot->window(0,65536,displayed,error) && displayed == unicode,
        "print spool decodes UTF16 surrogate pairs and removes only initial BOM");
    const auto spoolPath = snapshot->path();
    require(document->replace(document->size(),0,std::string("\x21\0",2),error),"append unsaved UTF16 piece");
    require(snapshot->window(0,65536,displayed,error) && displayed == unicode &&
        readFile(root/"encoded-hash") == encoded,"spool remains immutable after unsaved document edit");
    for (uint64_t p = 0;p <= unicode.size();++p) {
        if (p < unicode.size() && (static_cast<unsigned char>(unicode[p])&0xc0) == 0x80) continue;
        uint64_t source = 0,roundTrip = 0; std::string prefix;
        require(encodeDiskFragment(unicode.substr(0,p),"UTF-16 LE",prefix,error),error);
        require(snapshot->sourcePosition(p,source,progress,error) && source == 2+prefix.size() &&
            snapshot->utf8Position(source,roundTrip,progress,error) && roundTrip == p,
            "immutable UTF-8/source mapping retains BOM and surrogate positions after original edit");
    }
    std::string rawDraft;
    require(document->read(0,static_cast<size_t>(document->size()),rawDraft,error) && rawDraft == encoded+std::string("\x21\0",2),
        "raw hash source includes unsaved disk pieces");
    require(StreamArtifacts::hash(reader,document->size(),Hash::Sha256,progress,result,error) &&
        result != "f50bf3d14a35edb83ef43fc48fe3ea79eaf6d601cbd74d0ff13d3d59e9dd7892","draft hash changes without saving original");
    snapshot.reset(); require(!fs::exists(fs::u8path(spoolPath)),"last spool owner deletes temporary files");
    document->discard(); document.reset();

    write(root/"hex-spool",std::string("\0\xff""AB",4));
    document = DiskDocument::open((root/"hex-spool").u8string(),(root/"hash-cache").u8string(),progress,error);
    require(!!document,error);
    snapshot = StreamArtifacts::PrintSnapshot::create(*document,true,progress,error);
    require(snapshot && snapshot->window(0,65536,displayed,error) &&
        displayed == "0000000000000000  00 FF 41 42 ","hex spool preserves binary bytes and absolute offsets");
    progress.cancel = true;
    require(!StreamArtifacts::PrintSnapshot::create(*document,true,progress,error) &&
        !error.empty() && !document->modified(),"cancelled spool leaves document unchanged");
    progress.cancel = false;
    document->discard(); document.reset(); snapshot.reset();

    const auto large = root/"large-print.txt";
    const std::string content = std::string(9*1024*1024+65535,'x')+"中😀\r\n";
    write(large,std::string("\xef\xbb\xbf",3)+content);
    document = DiskDocument::open(large.u8string(),(root/"hash-cache").u8string(),progress,error);
    require(!!document,error);
    snapshot = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
    require(snapshot && snapshot->size() == content.size() && progress.bytes == document->size(),
        "full print spool has no ordinary 8MiB text limit");
    uint64_t pos = 0;
    while (pos < snapshot->size()) {
        require(snapshot->window(pos,65536,displayed,error) && !displayed.empty() && displayed.size() <= 65536 &&
            displayed == content.substr(static_cast<size_t>(pos),displayed.size()),"every bounded spool window matches independent text");
        pos += displayed.size();
    }
    // Deliberately straddle every byte of the final Chinese, emoji and CRLF.
    for (size_t tail = 1;tail < 10;++tail) {
        require(snapshot->window(content.size()-16,16-tail,displayed,error),"read window ending inside Unicode/CRLF");
        require(displayed.empty() || displayed.back() != '\r',"spool windows do not cut CRLF");
        std::string decoded;
        require(TextEncoding::decodeAs(displayed,"UTF-8",decoded,error),"spool windows never cut a UTF8 scalar");
    }
    progress.cancel = true;
    require(!StreamArtifacts::PrintSnapshot::create(*document,false,progress,error) && !document->modified(),
        "cancelled text spool does not create document edits");
    progress.cancel = false;
    document->discard(); document.reset(); snapshot.reset();

    // Observable external rewrite after hashing has begun must invalidate the result.
    const auto changing = root/"changing-hash";
    write(changing,std::string(12*1024*1024,'q'));
    result = "unchanged"; progress.bytes = 0;
    std::atomic<bool> finished{false},changed{false};
    std::thread mutation([&] {
        while (!progress.bytes.load() && !finished.load()) std::this_thread::yield();
        if (!finished.load()) { write(changing,"replacement"); changed = true; }
    });
    const bool ok = StreamArtifacts::hashFile(changing.u8string(),Hash::Sha256,progress,result,error);
    finished = true; mutation.join();
    require(changed && !ok && result == "unchanged" && !error.empty(),"concurrent file truncation is rejected without publishing mixed hash");
}

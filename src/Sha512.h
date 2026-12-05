#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

// Portable SHA-512, following FIPS 180-4 sections 4.1.3, 4.2.3 and 6.4.
// Input is consumed incrementally; only one 1024-bit block is retained.
class Sha512 {
    std::array<uint64_t,8> state_ = {
        0x6a09e667f3bcc908ULL,0xbb67ae8584caa73bULL,0x3c6ef372fe94f82bULL,0xa54ff53a5f1d36f1ULL,
        0x510e527fade682d1ULL,0x9b05688c2b3e6c1fULL,0x1f83d9abfb41bd6bULL,0x5be0cd19137e2179ULL};
    std::array<unsigned char,128> block_{};
    size_t used_ = 0;
    uint64_t bitsLow_ = 0,bitsHigh_ = 0;
    static uint64_t rotate(uint64_t x,unsigned n) { return (x>>n)|(x<<(64-n)); }
    void compress() {
        static constexpr uint64_t k[] = {
            0x428a2f98d728ae22ULL,0x7137449123ef65cdULL,0xb5c0fbcfec4d3b2fULL,0xe9b5dba58189dbbcULL,
            0x3956c25bf348b538ULL,0x59f111f1b605d019ULL,0x923f82a4af194f9bULL,0xab1c5ed5da6d8118ULL,
            0xd807aa98a3030242ULL,0x12835b0145706fbeULL,0x243185be4ee4b28cULL,0x550c7dc3d5ffb4e2ULL,
            0x72be5d74f27b896fULL,0x80deb1fe3b1696b1ULL,0x9bdc06a725c71235ULL,0xc19bf174cf692694ULL,
            0xe49b69c19ef14ad2ULL,0xefbe4786384f25e3ULL,0x0fc19dc68b8cd5b5ULL,0x240ca1cc77ac9c65ULL,
            0x2de92c6f592b0275ULL,0x4a7484aa6ea6e483ULL,0x5cb0a9dcbd41fbd4ULL,0x76f988da831153b5ULL,
            0x983e5152ee66dfabULL,0xa831c66d2db43210ULL,0xb00327c898fb213fULL,0xbf597fc7beef0ee4ULL,
            0xc6e00bf33da88fc2ULL,0xd5a79147930aa725ULL,0x06ca6351e003826fULL,0x142929670a0e6e70ULL,
            0x27b70a8546d22ffcULL,0x2e1b21385c26c926ULL,0x4d2c6dfc5ac42aedULL,0x53380d139d95b3dfULL,
            0x650a73548baf63deULL,0x766a0abb3c77b2a8ULL,0x81c2c92e47edaee6ULL,0x92722c851482353bULL,
            0xa2bfe8a14cf10364ULL,0xa81a664bbc423001ULL,0xc24b8b70d0f89791ULL,0xc76c51a30654be30ULL,
            0xd192e819d6ef5218ULL,0xd69906245565a910ULL,0xf40e35855771202aULL,0x106aa07032bbd1b8ULL,
            0x19a4c116b8d2d0c8ULL,0x1e376c085141ab53ULL,0x2748774cdf8eeb99ULL,0x34b0bcb5e19b48a8ULL,
            0x391c0cb3c5c95a63ULL,0x4ed8aa4ae3418acbULL,0x5b9cca4f7763e373ULL,0x682e6ff3d6b2b8a3ULL,
            0x748f82ee5defb2fcULL,0x78a5636f43172f60ULL,0x84c87814a1f0ab72ULL,0x8cc702081a6439ecULL,
            0x90befffa23631e28ULL,0xa4506cebde82bde9ULL,0xbef9a3f7b2c67915ULL,0xc67178f2e372532bULL,
            0xca273eceea26619cULL,0xd186b8c721c0c207ULL,0xeada7dd6cde0eb1eULL,0xf57d4f7fee6ed178ULL,
            0x06f067aa72176fbaULL,0x0a637dc5a2c898a6ULL,0x113f9804bef90daeULL,0x1b710b35131c471bULL,
            0x28db77f523047d84ULL,0x32caab7b40c72493ULL,0x3c9ebe0a15c9bebcULL,0x431d67c49c100d4cULL,
            0x4cc5d4becb3e42b6ULL,0x597f299cfc657e2aULL,0x5fcb6fab3ad6faecULL,0x6c44198c4a475817ULL};
        std::array<uint64_t,80> w{};
        for (size_t i = 0;i < 16;++i)
            for (size_t j = 0;j < 8;++j) w[i] = (w[i]<<8)|block_[8*i+j];
        for (size_t i = 16;i < w.size();++i) {
            const auto a = w[i-15],b = w[i-2];
            w[i] = w[i-16]+(rotate(a,1)^rotate(a,8)^(a>>7))+w[i-7]+(rotate(b,19)^rotate(b,61)^(b>>6));
        }
        auto a = state_[0],b = state_[1],c = state_[2],d = state_[3];
        auto e = state_[4],f = state_[5],g = state_[6],h = state_[7];
        for (size_t i = 0;i < w.size();++i) {
            const auto t1 = h+(rotate(e,14)^rotate(e,18)^rotate(e,41))+((e&f)^(~e&g))+k[i]+w[i];
            const auto t2 = (rotate(a,28)^rotate(a,34)^rotate(a,39))+((a&b)^(a&c)^(b&c));
            h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        const std::array<uint64_t,8> next{a,b,c,d,e,f,g,h};
        for (size_t i = 0;i < state_.size();++i) state_[i] += next[i];
    }
public:
    void add(const void *data,size_t count) {
        const auto *bytes = static_cast<const unsigned char *>(data);
        const auto previous = bitsLow_;
        bitsLow_ += static_cast<uint64_t>(count)<<3;
        bitsHigh_ += (static_cast<uint64_t>(count)>>61)+(bitsLow_ < previous ? 1 : 0);
        while (count) {
            const auto n = std::min(count,block_.size()-used_);
            std::copy_n(bytes,n,block_.data()+used_); bytes += n; count -= n; used_ += n;
            if (used_ == block_.size()) { compress(); used_ = 0; }
        }
    }
    std::string hex() const {
        auto copy = *this;
        copy.block_[copy.used_++] = 0x80;
        if (copy.used_ > 112) {
            std::fill(copy.block_.begin()+copy.used_,copy.block_.end(),0); copy.compress(); copy.used_ = 0;
        }
        std::fill(copy.block_.begin()+copy.used_,copy.block_.begin()+112,0);
        for (size_t i = 0;i < 8;++i) {
            copy.block_[119-i] = static_cast<unsigned char>(copy.bitsHigh_>>(i*8));
            copy.block_[127-i] = static_cast<unsigned char>(copy.bitsLow_>>(i*8));
        }
        copy.compress();
        static constexpr char digits[] = "0123456789abcdef";
        std::string result; result.reserve(128);
        for (auto word : copy.state_) for (int shift = 60;shift >= 0;shift -= 4) result += digits[(word>>shift)&15];
        return result;
    }
};

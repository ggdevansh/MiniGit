// sha1.cpp — SHA-1 (FIPS 180-1) and hex helpers.
//
// This is a stock, straightforward implementation of the published algorithm; it
// is deliberately NOT the interesting part of this project. It exists only so the
// build needs no crypto dependency beyond zlib. Swapping in OpenSSL's SHA1() is a
// two-line change (see PROGRESS.md).

#include "mygit.hpp"

#include <array>
#include <cstring>
#include <stdexcept>

namespace mygit {
namespace {

inline uint32_t rotl(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }

void processBlock(const uint8_t* block, std::array<uint32_t, 5>& h) {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) {
        w[i] = (uint32_t(block[i * 4]) << 24) | (uint32_t(block[i * 4 + 1]) << 16) |
               (uint32_t(block[i * 4 + 2]) << 8) | uint32_t(block[i * 4 + 3]);
    }
    for (int i = 16; i < 80; ++i) {
        w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    }

    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i) {
        uint32_t f, k;
        if (i < 20) {
            f = (b & c) | (~b & d);
            k = 0x5A827999u;
        } else if (i < 40) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1u;
        } else if (i < 60) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCu;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6u;
        }
        uint32_t tmp = rotl(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rotl(b, 30);
        b = a;
        a = tmp;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
}

}  // namespace

std::string sha1Raw(const std::string& data) {
    std::array<uint32_t, 5> h{0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};

    const uint8_t* p = reinterpret_cast<const uint8_t*>(data.data());
    size_t n = data.size();
    size_t full = n / 64;
    for (size_t i = 0; i < full; ++i) processBlock(p + i * 64, h);

    // Pad: 0x80, zeros, then the 64-bit big-endian bit length.
    uint8_t tail[128] = {0};
    size_t rem = n - full * 64;
    std::memcpy(tail, p + full * 64, rem);
    tail[rem] = 0x80;
    size_t tailLen = (rem < 56) ? 64 : 128;
    uint64_t bits = uint64_t(n) * 8;
    for (int i = 0; i < 8; ++i) tail[tailLen - 1 - i] = uint8_t(bits >> (8 * i));
    for (size_t off = 0; off < tailLen; off += 64) processBlock(tail + off, h);

    std::string out(20, '\0');
    for (int i = 0; i < 5; ++i) {
        out[i * 4 + 0] = char(h[i] >> 24);
        out[i * 4 + 1] = char(h[i] >> 16);
        out[i * 4 + 2] = char(h[i] >> 8);
        out[i * 4 + 3] = char(h[i]);
    }
    return out;
}

std::string toHex(const std::string& raw) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(raw.size() * 2);
    for (unsigned char c : raw) {
        out.push_back(digits[c >> 4]);
        out.push_back(digits[c & 0xF]);
    }
    return out;
}

std::string fromHex(const std::string& hex) {
    if (hex.size() % 2 != 0) throw std::runtime_error("odd-length hex string");
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        throw std::runtime_error("invalid hex digit");
    };
    std::string out;
    out.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        out.push_back(char(nibble(hex[i]) * 16 + nibble(hex[i + 1])));
    }
    return out;
}

std::string sha1Hex(const std::string& data) { return toHex(sha1Raw(data)); }

}  // namespace mygit

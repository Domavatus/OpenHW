#pragma once
// The subset of CNG used by the shared sources: one-shot and incremental SHA-256.
#include <windows.h>
#include <array>
#include <vector>

typedef LONG NTSTATUS;
typedef UCHAR *PUCHAR;
typedef void *BCRYPT_ALG_HANDLE;
typedef void *BCRYPT_HASH_HANDLE;
#define BCRYPT_SHA256_ALGORITHM L"SHA256"
#define BCRYPT_SHA256_ALG_HANDLE (reinterpret_cast<BCRYPT_ALG_HANDLE>(0x41))
#ifndef BCRYPT_SUCCESS
#define BCRYPT_SUCCESS(status) ((status) >= 0)
#endif

namespace hwlinux {
inline std::array<unsigned char, 32> sha256(const unsigned char *data, size_t size)
{
    static constexpr uint32_t k[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    auto rotate = [](uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    auto block = [&](const unsigned char *p) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = uint32_t(p[i*4]) << 24 | uint32_t(p[i*4+1]) << 16 | uint32_t(p[i*4+2]) << 8 | p[i*4+3];
        for (int i = 16; i < 64; ++i)
            w[i] = w[i-16] + w[i-7] + (rotate(w[i-15],7) ^ rotate(w[i-15],18) ^ (w[i-15] >> 3))
                 + (rotate(w[i-2],17) ^ rotate(w[i-2],19) ^ (w[i-2] >> 10));
        uint32_t v[8];
        std::memcpy(v, h, sizeof(v));
        for (int i = 0; i < 64; ++i) {
            const uint32_t a = v[7] + (rotate(v[4],6) ^ rotate(v[4],11) ^ rotate(v[4],25))
                + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
            const uint32_t b = (rotate(v[0],2) ^ rotate(v[0],13) ^ rotate(v[0],22))
                + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + a;
            v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = a + b;
        }
        for (int i = 0; i < 8; ++i) h[i] += v[i];
    };
    size_t offset = 0;
    for (; size - offset >= 64; offset += 64) block(data + offset);
    unsigned char tail[128] = {};
    const size_t rest = size - offset;
    if (rest) std::memcpy(tail, data + offset, rest);
    tail[rest] = 0x80;
    const size_t total = rest < 56 ? 64 : 128;
    const uint64_t bits = uint64_t(size) * 8;
    for (int i = 0; i < 8; ++i) tail[total - 1 - i] = static_cast<unsigned char>(bits >> (8 * i));
    block(tail);
    if (total == 128) block(tail + 64);
    std::array<unsigned char, 32> result;
    for (int i = 0; i < 32; ++i) result[i] = static_cast<unsigned char>(h[i / 4] >> (24 - 8 * (i % 4)));
    return result;
}
}

inline NTSTATUS BCryptOpenAlgorithmProvider(BCRYPT_ALG_HANDLE *algorithm, const wchar_t *, const wchar_t *, ULONG)
{ *algorithm = BCRYPT_SHA256_ALG_HANDLE; return 0; }
inline NTSTATUS BCryptCloseAlgorithmProvider(BCRYPT_ALG_HANDLE, ULONG) { return 0; }
inline NTSTATUS BCryptHash(BCRYPT_ALG_HANDLE, PUCHAR, ULONG, PUCHAR data, ULONG size, PUCHAR output, ULONG outputSize)
{
    if (outputSize != 32) return -1;
    const auto digest = hwlinux::sha256(data, size);
    std::memcpy(output, digest.data(), digest.size());
    return 0;
}
inline NTSTATUS BCryptCreateHash(BCRYPT_ALG_HANDLE, BCRYPT_HASH_HANDLE *hash, PUCHAR, ULONG, PUCHAR, ULONG, ULONG)
{ *hash = new std::vector<unsigned char>; return 0; }
inline NTSTATUS BCryptHashData(BCRYPT_HASH_HANDLE hash, PUCHAR data, ULONG size, ULONG)
{ auto &bytes = *static_cast<std::vector<unsigned char>*>(hash); bytes.insert(bytes.end(), data, data + size); return 0; }
inline NTSTATUS BCryptFinishHash(BCRYPT_HASH_HANDLE hash, PUCHAR output, ULONG outputSize, ULONG)
{ auto &bytes = *static_cast<std::vector<unsigned char>*>(hash); return BCryptHash(nullptr, nullptr, 0, bytes.data(), ULONG(bytes.size()), output, outputSize); }
inline NTSTATUS BCryptDestroyHash(BCRYPT_HASH_HANDLE hash) { delete static_cast<std::vector<unsigned char>*>(hash); return 0; }

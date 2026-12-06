// SPDX-License-Identifier: MIT
// Independently serialised offline regtest fixture. No native chain activation.
#include <xnuva_randomx/engine.h>
#include <openssl/sha.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using Bytes = std::vector<std::uint8_t>;
using Hash = std::array<std::uint8_t, 32>;
void AppendLE(Bytes& out, std::uint64_t value, unsigned size)
{
    for (unsigned i = 0; i < size; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8*i)));
}
Hash Sha(std::span<const std::uint8_t> bytes)
{
    Hash result{};
    if (!SHA256(bytes.data(), bytes.size(), result.data())) throw std::runtime_error("SHA256 failed");
    return result;
}
Hash DoubleSha(std::span<const std::uint8_t> bytes) { return Sha(Sha(bytes)); }
std::string Display(const Hash& hash)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string out;
    for (auto i = hash.rbegin(); i != hash.rend(); ++i) {
        out += digits[*i >> 4]; out += digits[*i & 15];
    }
    return out;
}
void Require(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}
int main()
{
    try {
        constexpr std::string_view message = "E pluribus unum";
        constexpr std::string_view domain = "Uminta/Profundus/regtest/genesis/RandomX-v2";
        constexpr std::uint32_t timestamp = 1796515200;
        constexpr std::uint32_t bits = 0x207fffff;
        Bytes tx;
        AppendLE(tx, 1, 4); tx.push_back(1);
        tx.insert(tx.end(), 32, 0); AppendLE(tx, 0xffffffff, 4);
        tx.push_back(message.size()+1); tx.push_back(message.size());
        tx.insert(tx.end(), message.begin(), message.end());
        AppendLE(tx, 0xffffffff, 4); tx.push_back(1);
        AppendLE(tx, 0, 8); tx.push_back(1); tx.push_back(0x6a);
        AppendLE(tx, 0, 4);
        const auto merkle = DoubleSha(tx);
        Require(Display(merkle) == "c9f72ebd8c0c10b4daa4500031861ba71082f6216f2fc4c747e5b398aee7ecf7", "merkle reference mismatch");
        Bytes header;
        AppendLE(header, 1, 4); header.insert(header.end(), 32, 0);
        header.insert(header.end(), merkle.begin(), merkle.end());
        AppendLE(header, timestamp, 4); AppendLE(header, bits, 4); AppendLE(header, 0, 4);
        Require(header.size()==80, "header length mismatch");
        Require(Display(DoubleSha(header))=="f6a04b942988f723eb75d4d39e32220b33401ffcf48594773460dc19f6aa7d2f", "nonce-zero header mismatch");
        const Bytes key_domain(domain.begin(), domain.end());
        const auto seed = Sha(key_domain);
        Require(Display(seed)=="2f9475f4543ada6e5bb92a9d9d914de0f57d58a387907bec6c5c0b3e753cca3a", "seed reference mismatch");
        Hash target{};
        target[29]=0xff; target[30]=0xff; target[31]=0x7f;
        const auto exceeds = [&target](const Hash& digest) {
            return std::lexicographical_compare(target.rbegin(), target.rend(), digest.rbegin(), digest.rend());
        };
        xnuva::randomx_foundation::LightHasher hasher(std::as_bytes(std::span{seed}));
        for (std::uint32_t nonce=0; nonce<65536; ++nonce) {
            for (unsigned j=0;j<4;++j) header[76+j]=static_cast<std::uint8_t>(nonce>>(8*j));
            const auto digest=hasher.Hash80ByteHeader(std::as_bytes(std::span{header}));
            if (exceeds(digest)) continue;
            {
                xnuva::randomx_foundation::LightHasher independent(std::as_bytes(std::span{seed}));
                Require(independent.Hash80ByteHeader(std::as_bytes(std::span{header}))==digest, "independent engine instance mismatch");
            }
            std::cout << "DEVELOPMENT REGTEST CANDIDATE ONLY\n"
                      << "time=" << timestamp << "\nbits=207fffff\nnonce=" << nonce
                      << "\nmerkle=" << Display(merkle)
                      << "\nblock_id=" << Display(DoubleSha(header))
                      << "\nrandomx_proof=" << Display(digest)
                      << "\nseed_display=" << Display(seed) << '\n';
            return 0;
        }
        throw std::runtime_error("bounded genesis search exhausted");
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n'; return 1;
    }
}

// SPDX-License-Identifier: MIT
// Standalone fixture for the process-local cache; no RandomX hashing is performed.
#include <crypto/pow/randomx_digest_cache.h>
#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <map>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

using Header = std::array<unsigned char, 80>;
using Seed = std::array<unsigned char, 32>;
using Key = std::pair<Header, Seed>;

int main()
{
    xnuva::pow::RandomXDigestCache<Key, unsigned, 8> actual;
    std::map<Key, unsigned> previous;
    std::uint32_t state = 12345;
    for (unsigned i = 0; i < 20000; ++i) {
        state = state * 1664525u + 1013904223u;
        Key key{};
        key.first.back() = (state >> 16) % 8;
        key.second.front() = (state >> 24) % 4;
        if (state & 1u) {
            if (previous.size() >= 8) previous.clear();
            previous.emplace(key, i);
            actual.Remember(key, i);
        } else {
            const auto it = previous.find(key);
            const auto expected = it == previous.end() ? std::optional<unsigned>{} : std::optional<unsigned>{it->second};
            assert(actual.Find(key) == expected);
        }
    }
    xnuva::pow::RandomXDigestCache<Key, unsigned, 8192> parallel;
    std::atomic<bool> correct{true};
    {
        std::vector<std::jthread> workers;
        for (unsigned worker = 0; worker < 8; ++worker) {
            workers.emplace_back([&,worker] {
                for (unsigned i = 0; i < 32; ++i) {
                    Key key{};
                    key.first.back() = i;
                    key.second.front() = worker;
                    const unsigned digest = worker * 32 + i;
                    parallel.Remember(key, digest);
                    if (parallel.Find(key) != digest) correct = false;
                }
            });
        }
    }
    assert(correct);
    std::cout << "PASS: 20000 differential operations and 256 concurrent insert/lookups\n";
}

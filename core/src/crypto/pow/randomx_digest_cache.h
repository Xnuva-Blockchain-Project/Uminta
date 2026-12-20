// SPDX-License-Identifier: MIT
#ifndef BITCOIN_CRYPTO_POW_RANDOMX_DIGEST_CACHE_H
#define BITCOIN_CRYPTO_POW_RANDOMX_DIGEST_CACHE_H

#include <cstddef>
#include <map>
#include <mutex>
#include <optional>

namespace xnuva::pow {

// Process-local digest memoization only. Key must bind every byte of both
// header and seed. Never cache ancestry, target checks or validity verdicts.
// Separate lookup and insertion keep expensive hashing outside the lock.
template <typename Key, typename Digest, std::size_t Capacity>
class RandomXDigestCache
{
    static_assert(Capacity > 0);
    std::mutex m_mutex;
    std::map<Key, Digest> m_digests;

public:
    std::optional<Digest> Find(const Key& key)
    {
        const std::lock_guard lock(m_mutex);
        const auto it = m_digests.find(key);
        if (it == m_digests.end()) return std::nullopt;
        return it->second;
    }

    void Remember(const Key& key, const Digest& digest)
    {
        const std::lock_guard lock(m_mutex);
        // Retain the reference adapter's existing bounded clear-on-full
        // policy, including duplicate insertion at the capacity boundary.
        if (m_digests.size() >= Capacity) m_digests.clear();
        m_digests.emplace(key, digest);
    }
};

} // namespace xnuva::pow

#endif // BITCOIN_CRYPTO_POW_RANDOMX_DIGEST_CACHE_H

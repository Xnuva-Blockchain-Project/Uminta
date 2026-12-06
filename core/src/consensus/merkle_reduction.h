// Copyright (c) 2015-present The Bitcoin Core developers
// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license, see COPYING.
#ifndef XNUVA_CONSENSUS_MERKLE_REDUCTION_H
#define XNUVA_CONSENSUS_MERKLE_REDUCTION_H

#include <cstddef>
#include <vector>

namespace xnuva::merkle {

// Historical duplicate-last tree. NOT recommended for new commitment formats:
// distinct leaf lists can share a root. Detect equal siblings BEFORE padding.
// The caller must enforce mutation rejection wherever required by its protocol.
// reduce_pairs receives an even, nonempty level and writes each pair's hash
// to its corresponding slot in the first half without resizing the vector.
// The consumer supplies the exact hash function and empty-root representation.
template <typename Hash, typename ReducePairs>
Hash ReduceRoot(std::vector<Hash> hashes, bool* mutated, ReducePairs reduce_pairs)
{
    bool mutation = false;
    while (hashes.size() > 1) {
        if (mutated) {
            for (std::size_t pos = 0; pos + 1 < hashes.size(); pos += 2) {
                if (hashes[pos] == hashes[pos + 1]) mutation = true;
            }
        }
        if (hashes.size() & 1) hashes.push_back(hashes.back());
        reduce_pairs(hashes);
        hashes.resize(hashes.size() / 2);
    }
    if (mutated) *mutated = mutation;
    if (hashes.empty()) return Hash{};
    return hashes[0];
}

} // namespace xnuva::merkle
#endif

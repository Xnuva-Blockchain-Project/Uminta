// Copyright (c) 2015-present The Bitcoin Core developers
// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license, see COPYING.
#ifndef XNUVA_CONSENSUS_MERKLE_PATH_H
#define XNUVA_CONSENSUS_MERKLE_PATH_H
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace xnuva::merkle {

// Fixed-depth historical path calculation; at most UINT32_MAX leaves.
template <typename Hash, typename PairHash>
void ComputePath(const std::vector<Hash>& leaves, std::uint32_t leaf_pos,
                 std::vector<Hash>& path, PairHash pair_hash)
{
    path.clear();
    if (leaves.size() > UINT32_MAX || leaf_pos >= leaves.size()) {
        return;
    }
    // count is the number of leaves processed so far.
    std::uint64_t count = 0;
    // inner is an array of eagerly computed subtree hashes, indexed by tree
    // level (0 being the leaves).
    // For example, when count is 25 (11001 in binary), inner[4] is the hash of
    // the first 16 leaves, inner[3] of the next 8 leaves, and inner[0] equal to
    // the last leaf. The other inner entries are undefined.
    Hash inner[33];
    // Which position in inner is a hash that depends on the matching leaf.
    int matchlevel = -1;
    // First process all leaves into 'inner' values.
    while (count < leaves.size()) {
        Hash h = leaves[count];
        bool matchh = count == leaf_pos;
        count++;
        int level;
        // For each of the lower bits in count that are 0, do 1 step. Each
        // corresponds to an inner value that existed before processing the
        // current leaf, and each needs a hash to combine it.
        for (level = 0; !(count & ((std::uint64_t{1}) << level)); level++) {
            if (matchh) {
                path.push_back(inner[level]);
            } else if (matchlevel == level) {
                path.push_back(h);
                matchh = true;
            }
            h = pair_hash(inner[level], h);
        }
        // Store the resulting hash at inner position level.
        inner[level] = h;
        if (matchh) {
            matchlevel = level;
        }
    }
    // Do a final 'sweep' over the rightmost branch of the tree to process
    // odd levels, and reduce everything to a single top value.
    // Level is the level (counted from the bottom) up to which we've sweeped.
    int level = 0;
    // As long as bit number level in count is zero, skip it. It means there
    // is nothing left at this level.
    while (!(count & ((std::uint64_t{1}) << level))) {
        level++;
    }
    Hash h = inner[level];
    bool matchh = matchlevel == level;
    while (count != ((std::uint64_t{1}) << level)) {
        // If we reach this point, h is an inner value that is not the top.
        // We combine it with itself (the historical rule for odd levels in
        // the tree) to produce a higher level one.
        if (matchh) {
            path.push_back(h);
        }
        h = pair_hash(h, h);
        // Increment count to the value it would have if two entries at this
        // level had existed.
        count += ((std::uint64_t{1}) << level);
        level++;
        // And propagate the result upwards accordingly.
        while (!(count & ((std::uint64_t{1}) << level))) {
            if (matchh) {
                path.push_back(inner[level]);
            } else if (matchlevel == level) {
                path.push_back(h);
                matchh = true;
            }
            h = pair_hash(inner[level], h);
            level++;
        }
    }
}


// Reconstruct a historical inclusion root with explicit leaf count and
// index. Reject wrong depth and inconsistent duplicate-last padding.
// The expected root and leaf count must be authenticated by the caller.
// A branch alone cannot establish full-tree mutation freedom, block
// validity, transaction authorization or chain membership.
template <typename Hash, typename PairHash>
std::optional<Hash> ReconstructRoot(Hash leaf, std::uint32_t position,
    std::uint32_t count, std::span<const Hash> path, PairHash pair_hash)
{
    if (count == 0 || position >= count || path.size() > 32) return std::nullopt;
    std::size_t level = 0;
    while (count > 1) {
        if (level == path.size()) return std::nullopt;
        const auto& sibling = path[level++];
        const bool right = (position & 1U) != 0;
        if (!right && position == count - 1 && sibling != leaf)
            return std::nullopt;
        leaf = right ? pair_hash(sibling, leaf) : pair_hash(leaf, sibling);
        position >>= 1;
        count = count / 2 + count % 2;
    }
    if (level != path.size()) return std::nullopt;
    return leaf;
}

} // namespace xnuva::merkle
#endif

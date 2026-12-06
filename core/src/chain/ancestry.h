// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-present The Bitcoin Core developers
// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license, see COPYING.
#ifndef XNUVA_CHAIN_ANCESTRY_H
#define XNUVA_CHAIN_ANCESTRY_H
#include <algorithm>
#include <cassert>
#include <vector>

namespace xnuva::chain {
// Caller owns a valid, immutable index graph for the duration of traversal.
// Parent and skip pointers must refer to the correct heights on its ancestry.
// This is navigation, not authentication or fork-choice policy.
/** Turn the lowest '1' bit in the binary representation of a number into a '0'. */
inline constexpr int InvertLowestOne(int n) { return n & (n - 1); }

/** Compute what height to jump back to with the CBlockIndex::pskip pointer. */
inline constexpr int GetSkipHeight(int height) {
    if (height < 2)
        return 0;

    // Determine which height to jump back to. Any number strictly lower than height is acceptable,
    // but the following expression seems to perform well in simulations (max 110 steps to go back
    // up to 2**18 blocks).
    return (height & 1) ? InvertLowestOne(InvertLowestOne(height - 1)) + 1 : InvertLowestOne(height);
}

template <typename Index>
const Index* GetAncestor(const Index* tip, int height)
{
    if (height > tip->nHeight || height < 0) {
        return nullptr;
    }

    const Index* pindexWalk = tip;
    int heightWalk = tip->nHeight;
    while (heightWalk > height) {
        int heightSkip = GetSkipHeight(heightWalk);
        int heightSkipPrev = GetSkipHeight(heightWalk - 1);
        if (pindexWalk->pskip != nullptr &&
            (heightSkip == height ||
             (heightSkip > height && !(heightSkipPrev < heightSkip - 2 &&
                                       heightSkipPrev >= height)))) {
            // Only follow pskip if pprev->pskip isn't better than pskip->pprev.
            pindexWalk = pindexWalk->pskip;
            heightWalk = heightSkip;
        } else {
            assert(pindexWalk->pprev);
            pindexWalk = pindexWalk->pprev;
            heightWalk--;
        }
    }
    return pindexWalk;
}

// Hash extraction is supplied by the consumer. Locator spacing and ordering
// match the historical implementation; wire encoding remains in the core.
template <typename Hash, typename Index, typename HashOf>
std::vector<Hash> LocatorEntries(const Index* index, HashOf hash_of)
{
    int step = 1;
    std::vector<Hash> have;
    if (index == nullptr) return have;

    have.reserve(32);
    while (index) {
        have.emplace_back(hash_of(*index));
        if (index->nHeight == 0) break;
        // Exponentially larger steps back, plus the genesis block.
        int height = std::max(index->nHeight - step, 0);
        // Use skiplist.
        index = GetAncestor(index, height);
        if (have.size() > 10) step *= 2;
    }
    return have;
}

// Requires non-null nodes in the same valid rooted graph with correctly
// populated skip links. The caller supplies its existing invariant checker.
/** Find the last common ancestor two blocks have.
 *  Both pa and pb must be non-nullptr. */
template <typename Index, typename Check>
const Index* LastCommonAncestor(const Index* pa, const Index* pb, Check check) {
    // First rewind to the last common height (the forking point cannot be past one of the two).
    if (pa->nHeight > pb->nHeight) {
        pa = GetAncestor(pa, pb->nHeight);
    } else if (pb->nHeight > pa->nHeight) {
        pb = GetAncestor(pb, pa->nHeight);
    }
    while (pa != pb) {
        // Jump back until pa and pb have a common "skip" ancestor.
        while (pa->pskip != pb->pskip) {
            // This logic relies on the property that equal-height blocks have equal-height skip
            // pointers.
            check(pa->nHeight == pb->nHeight);
            check(pa->pskip->nHeight == pb->pskip->nHeight);
            pa = pa->pskip;
            pb = pb->pskip;
        }
        // At this point, pa and pb are different, but have equal pskip. The forking point lies in
        // between pa/pb on the one end, and pa->pskip/pb->pskip on the other end.
        pa = pa->pprev;
        pb = pb->pprev;
    }
    return pa;
}

} // namespace xnuva::chain
#endif

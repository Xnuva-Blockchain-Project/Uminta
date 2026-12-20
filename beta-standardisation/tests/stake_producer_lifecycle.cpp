// SPDX-License-Identifier: MIT
#include <node/stake_producer_lifecycle.h>
#include <cassert>

struct Index {
    int hash;
    int GetBlockHash() const { return hash; }
};
struct Blockman {
    const Index* first;
    const Index* second;
    const Index* LookupBlockIndex(int hash) const
    {
        if (first && first->hash == hash) return first;
        if (second && second->hash == hash) return second;
        return nullptr;
    }
};
struct Chain {
    const Index* active;
    bool Contains(const Index* index) const { return index && index == active; }
};
struct Manager {
    Blockman m_blockman;
    Chain chain;
    const Chain& ActiveChain() const { return chain; }
};
int main()
{
    using namespace node::stake_producer;
    const Index a{1}, b{2};
    assert(!ParentIsCurrent(static_cast<const Index*>(nullptr), 1));
    assert(ParentIsCurrent(&a, 1));
    assert(!ParentIsCurrent(&a, 2));

    Manager manager{{&a, &b}, {&a}};
    assert(FindActiveAcceptedBlock(manager, 1) == &a);
    assert(FindActiveAcceptedBlock(manager, 2) == nullptr);
    assert(FindActiveAcceptedBlock(manager, 3) == nullptr);
    manager.chain.active = &b; // simulate active-chain selection changing
    assert(!ParentIsCurrent(&b, 1));
    assert(FindActiveAcceptedBlock(manager, 1) == nullptr);
    assert(FindActiveAcceptedBlock(manager, 2) == &b);
    manager.chain.active = nullptr;
    assert(FindActiveAcceptedBlock(manager, 2) == nullptr);
}

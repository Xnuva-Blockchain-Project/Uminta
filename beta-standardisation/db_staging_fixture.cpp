// SPDX-License-Identifier: MIT
// Standalone behavioural fixture; does not exercise actual LevelDB durability.
#include <txdb_batch_helpers.h>
#include <cassert>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

struct Coin { bool spent; bool IsSpent() const { return spent; } };
struct Dirty { bool dirty; Coin coin; bool IsDirty() const { return dirty; } };
struct Entry {int value; explicit Entry(const int* k):value(*k) {} };
struct Cursor {
    std::vector<std::pair<int,Dirty>> rows;
    std::vector<int> advanced;
    auto Begin() {return rows.begin();}
    auto End() {return rows.end();}
    auto NextAndMaybeErase(std::pair<int,Dirty>& entry) {
        advanced.push_back(entry.first);
        return rows.begin() + (&entry - rows.data()) + 1;
    }
};
struct Batch {
    std::vector<std::string> trace;
    std::size_t size{0};
    void Erase(int key) {trace.push_back("erase:"+std::to_string(key)); ++size;}
    void Erase(Entry key) {Erase(key.value);}
    void Write(int key,int value) {trace.push_back("write:"+std::to_string(key)+":"+std::to_string(value)); ++size;}
    void Write(int key,std::vector<int> values) {
        trace.push_back("heads:"+std::to_string(key)+":"+std::to_string(values.at(0))+":"+std::to_string(values.at(1))); ++size;
    }
    void Write(Entry key,Coin value) {Write(key.value,value.spent);}
    std::size_t ApproximateSize() const {return size;}
    void Flush() {trace.push_back("flush"); size=0;}
};
template <typename Writer>
std::size_t Previous(Cursor& cursor,Batch& batch,std::size_t limit,Writer write_partial) {
    std::size_t count=0;
    for(auto it=cursor.Begin();it!=cursor.End();) {
        if(it->second.IsDirty()) {
            Entry entry(&it->first);
            if(it->second.coin.IsSpent()) batch.Erase(entry);
            else batch.Write(entry,it->second.coin);
        }
        count++;
        it=cursor.NextAndMaybeErase(*it);
        if(batch.ApproximateSize()>limit) write_partial();
    }
    return count;
}
int main() {
    constexpr int best=100,heads=101,old_tip=200,new_tip=201;
    unsigned scenarios=0;
    for(unsigned mask=0;mask<256;++mask) for(std::size_t limit=0;limit<8;++limit) {
        Cursor a;
        for(unsigned i=0;i<4;++i) a.rows.push_back({static_cast<int>(i),{bool(mask&(1u<<i)),{bool(mask&(1u<<(i+4)))}}});
        auto b=a;
        Batch old_batch,new_batch;
        old_batch.Erase(best); old_batch.Write(heads,std::vector<int>{new_tip,old_tip});
        xnuva::chainstate::BeginCoinTransition(new_batch,best,heads,new_tip,old_tip);
        auto x=Previous(a,old_batch,limit,[&]{old_batch.Flush();});
        auto y=xnuva::chainstate::StageCoinEntries<Entry>(b,new_batch,limit,[&]{new_batch.Flush();});
        old_batch.Erase(heads); old_batch.Write(best,new_tip);
        xnuva::chainstate::FinishCoinTransition(new_batch,best,heads,new_tip);
        assert(x==y && a.advanced==b.advanced && old_batch.trace==new_batch.trace && old_batch.size==new_batch.size);
        ++scenarios;
    }
    Cursor c{{{1,{true,{false}}},{2,{true,{true}}}},{}};
    Batch batch;
    xnuva::chainstate::BeginCoinTransition(batch,best,heads,new_tip,old_tip);
    bool threw=false;
    try {
        xnuva::chainstate::StageCoinEntries<Entry>(c,batch,0,[]{throw std::runtime_error("write failure");});
        xnuva::chainstate::FinishCoinTransition(batch,best,heads,new_tip);
    } catch(const std::runtime_error&) {threw=true;}
    assert(threw && c.advanced.size()==1 && batch.trace.back()!="write:100:201");
    std::cout<<scenarios<<" differential staging scenarios and write-failure propagation PASS\n";
}

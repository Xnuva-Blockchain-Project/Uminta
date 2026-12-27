// SPDX-License-Identifier: MIT
#ifndef XNUVA_NODE_CPU_MINING_H
#define XNUVA_NODE_CPU_MINING_H
#include <consensus/amount.h>
#include <cstdint>
#include <optional>
#include <memory>
#include <string>
class CScript;
namespace node {
struct NodeContext;
struct CpuMiningStatus {
    std::string state;
    std::string algorithm;
    std::uint64_t hashes{};
    std::uint64_t accepted{};
    std::uint64_t rejected{};
    std::uint64_t stale{};
    CAmount accepted_rewards{};
    double hashes_per_second{};
    bool stopping{};
    bool finished{};
};
struct CpuMiningNetworkStatus {
    int height{};
    double difficulty{};
    CAmount next_subsidy{};
    std::string algorithm;
    std::optional<CAmount> next_stake_subsidy;
};
// Read-only snapshot of next-height public subsidies (excluding fees),
// work difficulty and active height. No producer permission is granted.
std::optional<CpuMiningNetworkStatus> GetCpuMiningNetworkStatus(NodeContext& node);
// Mainnet requires explicit startup opt-in, a synced chain and connected peers.
// Regtest remains available for isolated qualification.
bool CpuMiningReady(NodeContext& node);
// Local in-process CPU mining candidate. The owner must destroy it before
// node shutdown tears down chainstate. No wallet or RPC credentials retained.
class CpuMiningSession final {
public:
    CpuMiningSession(NodeContext& node, const CScript& reward, unsigned threads, bool wait_for_ready = false);
    ~CpuMiningSession();
    CpuMiningSession(const CpuMiningSession&) = delete;
    CpuMiningSession& operator=(const CpuMiningSession&) = delete;
    void requestStop();
    // Synchronous stop for the serialized headless RPC owner.
    void stopAndWait();
    CpuMiningStatus status() const;
private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};
}
#endif

// Copyright (c) 2025-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <init.h>
#include <interfaces/init.h>
#include <node/startup_recovery.h>
#include <util/signalinterrupt.h>
#include <rpc/server.h>

#include <boost/test/unit_test.hpp>
#include <test/util/common.h>
#include <test/util/setup_common.h>

using node::NodeContext;

//! Like BasicTestingSetup, but using regtest network instead of mainnet.
struct InitTestSetup : BasicTestingSetup {
    InitTestSetup() : BasicTestingSetup{ChainType::REGTEST} {}
};

BOOST_FIXTURE_TEST_SUITE(node_init_tests, InitTestSetup)

//! Custom implementation of interfaces::Init for testing.
class TestInit : public interfaces::Init
{
public:
    TestInit(NodeContext& node) : m_node(node)
    {
        InitContext(m_node);
        m_node.init = this;
    }
    std::unique_ptr<interfaces::Chain> makeChain() override { return interfaces::MakeChain(m_node); }
    std::unique_ptr<interfaces::WalletLoader> makeWalletLoader(interfaces::Chain& chain) override
    {
        return MakeWalletLoader(chain, *Assert(m_node.args));
    }
    NodeContext& m_node;
};

BOOST_AUTO_TEST_CASE(init_test)
{
    // Clear state set by BasicTestingSetup that AppInitMain assumes is unset.
    LogInstance().DisconnectTestLogger();
    m_node.args->SetConfigFilePath({});

    // Prevent the test from trying to listen on ports 8332 and 8333.
    m_node.args->ForceSetArg("-server", "0");
    m_node.args->ForceSetArg("-listen", "0");

    // Run through initialization and shutdown code.
    TestInit init{m_node};
    BOOST_CHECK(AppInitInterfaces(m_node));
    BOOST_CHECK(AppInitMain(m_node));
    Interrupt(m_node);
    Shutdown(m_node);
}

BOOST_AUTO_TEST_CASE(reindex_retry_preserves_shutdown)
{
    using node::DecideReindexRetry;
    using D = node::ReindexRetryDecision;
    util::SignalInterrupt signal;
    const auto requested = [&] { return bool{signal}; };
    int prompts{0};

    BOOST_CHECK(DecideReindexRetry(requested, [&] { ++prompts; return true; }) == D::RETRY);
    BOOST_CHECK(DecideReindexRetry(requested, [&] { ++prompts; return false; }) == D::DECLINED);
    BOOST_CHECK_EQUAL(prompts, 2);

    // Simulate shutdown arriving while the GUI confirmation is pending.
    BOOST_CHECK(DecideReindexRetry(requested, [&] {
        ++prompts;
        BOOST_REQUIRE(signal());
        return true;
    }) == D::INTERRUPTED);
    BOOST_CHECK(requested());
    BOOST_CHECK(DecideReindexRetry(requested, [&] { ++prompts; return true; }) == D::INTERRUPTED);
    BOOST_CHECK_EQUAL(prompts, 3);
    BOOST_CHECK(requested());
}

BOOST_AUTO_TEST_SUITE_END()

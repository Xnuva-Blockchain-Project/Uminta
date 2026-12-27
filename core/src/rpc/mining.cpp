// Copyright (c) 2010 Satoshi Nakamoto
// Copyright (c) 2009-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <bitcoin-build-config.h> // IWYU pragma: keep

#include <chain.h>
#include <chainparams.h>
#include <chainparamsbase.h>
#include <common/system.h>
#include <consensus/amount.h>
#include <consensus/consensus.h>
#include <consensus/merkle.h>
#include <consensus/founding_producer.h>
#include <key.h>
#include <interfaces/wallet.h>
#ifdef XNUVA_NATIVE_CPU_MINING
#include <node/cpu_mining.h>
#include <thread>
#endif
#include <script/interpreter.h>
#include <streams.h>
#include <algorithm>
#include <array>
#include <consensus/params.h>
#include <consensus/validation.h>
#include <core_io.h>
#include <deploymentinfo.h>
#include <deploymentstatus.h>
#include <interfaces/mining.h>
#include <key_io.h>
#include <net.h>
#include <node/context.h>
#include <node/founding_staking.h>
#include <node/miner.h>
#include <node/warnings.h>
#include <policy/ephemeral_policy.h>
#include <consensus/pow/pow_algorithm.h>
#include <crypto/pow/randomx.h>
#include <pow.h>
#include <rpc/blockchain.h>
#include <rpc/mining.h>
#include <rpc/server.h>
#include <rpc/server_util.h>
#include <rpc/util.h>
#include <script/descriptor.h>
#include <script/script.h>
#include <script/signingprovider.h>
#include <txmempool.h>
#include <univalue.h>
#include <util/signalinterrupt.h>
#include <util/strencodings.h>
#include <util/string.h>
#include <util/time.h>
#include <util/translation.h>
#include <validation.h>
#include <validationinterface.h>

#include <cstdint>
#include <memory>
#include <thread>
#include <chrono>
#include <mutex>

using interfaces::BlockRef;
using interfaces::BlockTemplate;
using interfaces::Mining;
using node::BlockAssembler;
using node::GetMinimumTime;
using node::NodeContext;
using node::RegenerateCommitments;
using node::UpdateTime;
using util::ToString;

/**
 * Return average network hashes per second based on the last 'lookup' blocks,
 * or from the last difficulty change if 'lookup' is -1.
 * If 'height' is -1, compute the estimate from current chain tip.
 * If 'height' is a valid block height, compute the estimate at the time when a given block was found.
 */
static UniValue GetNetworkHashPS(int lookup, int height, const CChain& active_chain) {
    if (lookup < -1 || lookup == 0) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid nblocks. Must be a positive number or -1.");
    }

    if (height < -1 || height > active_chain.Height()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Block does not exist at specified height");
    }

    const CBlockIndex* pb = active_chain.Tip();

    if (height >= 0) {
        pb = active_chain[height];
    }

    if (pb == nullptr || !pb->nHeight)
        return 0;

    // If lookup is -1, then use blocks since last difficulty change.
    if (lookup == -1)
        lookup = pb->nHeight % Params().GetConsensus().DifficultyAdjustmentInterval() + 1;

    // If lookup is larger than chain, then set it to chain length.
    if (lookup > pb->nHeight)
        lookup = pb->nHeight;

    const CBlockIndex* pb0 = pb;
    int64_t minTime = pb0->GetBlockTime();
    int64_t maxTime = minTime;
    for (int i = 0; i < lookup; i++) {
        pb0 = pb0->pprev;
        int64_t time = pb0->GetBlockTime();
        minTime = std::min(time, minTime);
        maxTime = std::max(time, maxTime);
    }

    // In case there's a situation where minTime == maxTime, we don't want a divide by zero exception.
    if (minTime == maxTime)
        return 0;

    arith_uint256 workDiff = pb->nChainWork - pb0->nChainWork;
    int64_t timeDiff = maxTime - minTime;

    return workDiff.getdouble() / timeDiff;
}

static RPCHelpMan getnetworkhashps()
{
    return RPCHelpMan{
        "getnetworkhashps",
        "Returns the estimated network hashes per second based on the last n blocks.\n"
                "Pass in [blocks] to override # of blocks, -1 specifies since last difficulty change.\n"
                "Pass in [height] to estimate the network speed at the time when a certain block was found.\n",
                {
                    {"nblocks", RPCArg::Type::NUM, RPCArg::Default{120}, "The number of previous blocks to calculate estimate from, or -1 for blocks since last difficulty change."},
                    {"height", RPCArg::Type::NUM, RPCArg::Default{-1}, "To estimate at the time of the given height."},
                },
                RPCResult{
                    RPCResult::Type::NUM, "", "Hashes per second estimated"},
                RPCExamples{
                    HelpExampleCli("getnetworkhashps", "")
            + HelpExampleRpc("getnetworkhashps", "")
                },
        [&](const RPCHelpMan& self, const JSONRPCRequest& request) -> UniValue
{
    ChainstateManager& chainman = EnsureAnyChainman(request.context);
    LOCK(cs_main);
    return GetNetworkHashPS(self.Arg<int>("nblocks"), self.Arg<int>("height"), chainman.ActiveChain());
},
    };
}

struct RandomXMiningContext {
    std::optional<uint256> seed;
    std::unique_ptr<xnuva::pow::RandomXFullHasher> hasher;
};

static bool GenerateBlock(ChainstateManager& chainman, CBlock&& block, uint64_t& max_tries, std::shared_ptr<const CBlock>& block_out, bool process_new_block, RandomXMiningContext& mining_context)
{
    block_out.reset();
    block.hashMerkleRoot = BlockMerkleRoot(block);

    // Select the algorithm and seed from the candidate's own ancestry.
    // Resolve them under cs_main; do not hold the lock while hashing.
    xnuva::consensus_pow::PoWAlgorithm algorithm;
    std::optional<uint256> randomx_seed;
    {
        LOCK(cs_main);
        const CBlockIndex* parent = chainman.ActiveChain().Tip();

        if (!parent || !parent->phashBlock ||
            block.hashPrevBlock != parent->GetBlockHash()) {
            throw JSONRPCError(RPC_INTERNAL_ERROR,
                               "Mining candidate parent is not the active tip");
        }

        const int height = parent->nHeight + 1;
        const auto selected = xnuva::consensus_pow::SelectPoWAlgorithm(
            height, chainman.GetConsensus());

        if (!selected) {
            throw JSONRPCError(RPC_INTERNAL_ERROR,
                               "Invalid Uminta mining algorithm policy");
        }
        algorithm = *selected;

        if (algorithm == xnuva::consensus_pow::PoWAlgorithm::RandomX) {
            const auto seed_height = xnuva::consensus_pow::RandomXSeedHeight(
                height, chainman.GetConsensus());

            if (!seed_height || *seed_height > parent->nHeight) {
                throw JSONRPCError(RPC_INTERNAL_ERROR,
                                   "Invalid RandomX seed height");
            }

            const CBlockIndex* ancestor =
                parent->GetAncestor(static_cast<int>(*seed_height));

            if (!ancestor || !ancestor->phashBlock ||
                !ancestor->IsValid(BLOCK_VALID_TREE)) {
                throw JSONRPCError(RPC_INTERNAL_ERROR,
                                   "RandomX seed ancestor unavailable");
            }
            randomx_seed = ancestor->GetBlockHash();
        }
    }

    // Reuse the full-memory dataset while the consensus seed is unchanged.
    // This context belongs only to the current RPC mining operation.
    if (randomx_seed) {
        if (!mining_context.hasher ||
            mining_context.seed != randomx_seed) {

            // Never continue hashing with a previous seed's dataset.
            mining_context.hasher.reset();
            mining_context.seed.reset();

            const std::span<const unsigned char> seed_bytes{
                randomx_seed->data(), randomx_seed->size()
            };

            mining_context.hasher =
                std::make_unique<xnuva::pow::RandomXFullHasher>(
                    std::as_bytes(seed_bytes), 1);

            mining_context.seed = randomx_seed;
        }
    }

    bool found_solution = false;

    while (max_tries > 0 && !chainman.m_interrupt) {
        const uint256 pow_hash =
            algorithm == xnuva::consensus_pow::PoWAlgorithm::RandomX
                ? mining_context.hasher->HashHeader(block)
                : block.GetPoWHash();

        --max_tries;

        if (CheckProofOfWork(pow_hash, block.nBits,
                             chainman.GetConsensus())) {
            found_solution = true;
            break;
        }

        if (block.nNonce == std::numeric_limits<uint32_t>::max()) {
            break;
        }

        ++block.nNonce;
    }

    // Never report an unmined candidate as a successful block.
    if (!found_solution || chainman.m_interrupt) {
        return false;
    }

    block_out = std::make_shared<const CBlock>(std::move(block));

    if (!process_new_block) return true;

    if (!chainman.ProcessNewBlock(block_out, /*force_processing=*/true, /*min_pow_checked=*/true, nullptr)) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "ProcessNewBlock, block not accepted");
    }

    return true;
}

static UniValue generateBlocks(ChainstateManager& chainman, Mining& miner, const CScript& coinbase_output_script, int nGenerate, uint64_t nMaxTries)
{
    UniValue blockHashes(UniValue::VARR);
    RandomXMiningContext mining_context;
    while (nGenerate > 0 && !chainman.m_interrupt) {
        std::unique_ptr<BlockTemplate> block_template(miner.createNewBlock({ .coinbase_output_script = coinbase_output_script, .include_dummy_extranonce = true }, /*cooldown=*/false));
        CHECK_NONFATAL(block_template);

        std::shared_ptr<const CBlock> block_out;
        if (!GenerateBlock(chainman, block_template->getBlock(), nMaxTries, block_out, /*process_new_block=*/true, mining_context)) {
            break;
        }

        if (block_out) {
            --nGenerate;
            blockHashes.push_back(block_out->GetHash().GetHex());
        }
    }
    return blockHashes;
}

static bool getScriptFromDescriptor(std::string_view descriptor, CScript& script, std::string& error)
{
    FlatSigningProvider key_provider;
    const auto descs = Parse(descriptor, key_provider, error, /* require_checksum = */ false);
    if (descs.empty()) return false;
    if (descs.size() > 1) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Multipath descriptor not accepted");
    }
    const auto& desc = descs.at(0);
    if (desc->IsRange()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Ranged descriptor not accepted. Maybe pass through deriveaddresses first?");
    }

    FlatSigningProvider provider;
    std::vector<CScript> scripts;
    if (!desc->Expand(0, key_provider, scripts, provider)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Cannot derive script without private keys");
    }

    // Combo descriptors can have 2 or 4 scripts, so we can't just check scripts.size() == 1
    CHECK_NONFATAL(scripts.size() > 0 && scripts.size() <= 4);

    if (scripts.size() == 1) {
        script = scripts.at(0);
    } else if (scripts.size() == 4) {
        // For uncompressed keys, take the 3rd script, since it is p2wpkh
        script = scripts.at(2);
    } else {
        // Else take the 2nd script, since it is p2pkh
        script = scripts.at(1);
    }

    return true;
}

static RPCHelpMan generatetodescriptor()
{
    return RPCHelpMan{
        "generatetodescriptor",
        "Mine to a specified descriptor and return the block hashes.",
        {
            {"num_blocks", RPCArg::Type::NUM, RPCArg::Optional::NO, "How many blocks are generated."},
            {"descriptor", RPCArg::Type::STR, RPCArg::Optional::NO, "The descriptor to send the newly generated bitcoin to."},
            {"maxtries", RPCArg::Type::NUM, RPCArg::Default{DEFAULT_MAX_TRIES}, "How many iterations to try."},
        },
        RPCResult{
            RPCResult::Type::ARR, "", "hashes of blocks generated",
            {
                {RPCResult::Type::STR_HEX, "", "blockhash"},
            }
        },
        RPCExamples{
            "\nGenerate 11 blocks to mydesc\n" + HelpExampleCli("generatetodescriptor", "11 \"mydesc\"")},
        [&](const RPCHelpMan& self, const JSONRPCRequest& request) -> UniValue
{
    const auto num_blocks{self.Arg<int>("num_blocks")};
    const auto max_tries{self.Arg<uint64_t>("maxtries")};

    CScript coinbase_output_script;
    std::string error;
    if (!getScriptFromDescriptor(self.Arg<std::string_view>("descriptor"), coinbase_output_script, error)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, error);
    }

    NodeContext& node = EnsureAnyNodeContext(request.context);
    Mining& miner = EnsureMining(node);
    ChainstateManager& chainman = EnsureChainman(node);

    return generateBlocks(chainman, miner, coinbase_output_script, num_blocks, max_tries);
},
    };
}

static RPCHelpMan generate()
{
    return RPCHelpMan{"generate", "has been replaced by the -generate cli option. Refer to -help for more information.", {}, {}, RPCExamples{""}, [&](const RPCHelpMan& self, const JSONRPCRequest& request) -> UniValue {
        throw JSONRPCError(RPC_METHOD_NOT_FOUND, self.ToString());
    }};
}

static RPCHelpMan generatetoaddress()
{
    return RPCHelpMan{"generatetoaddress",
        "Mine to a specified address and return the block hashes.",
         {
             {"nblocks", RPCArg::Type::NUM, RPCArg::Optional::NO, "How many blocks are generated."},
             {"address", RPCArg::Type::STR, RPCArg::Optional::NO, "The address to send the newly generated bitcoin to."},
             {"maxtries", RPCArg::Type::NUM, RPCArg::Default{DEFAULT_MAX_TRIES}, "How many iterations to try."},
         },
         RPCResult{
             RPCResult::Type::ARR, "", "hashes of blocks generated",
             {
                 {RPCResult::Type::STR_HEX, "", "blockhash"},
             }},
         RPCExamples{
            "\nGenerate 11 blocks to myaddress\n"
            + HelpExampleCli("generatetoaddress", "11 \"myaddress\"")
            + "If you are using the " CLIENT_NAME " wallet, you can get a new address to send the newly generated bitcoin to with:\n"
            + HelpExampleCli("getnewaddress", "")
                },
        [&](const RPCHelpMan& self, const JSONRPCRequest& request) -> UniValue
{
    const int num_blocks{request.params[0].getInt<int>()};
    const uint64_t max_tries{request.params[2].isNull() ? DEFAULT_MAX_TRIES : request.params[2].getInt<int>()};

    CTxDestination destination = DecodeDestination(request.params[1].get_str());
    if (!IsValidDestination(destination)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Error: Invalid address");
    }

    NodeContext& node = EnsureAnyNodeContext(request.context);
    Mining& miner = EnsureMining(node);
    ChainstateManager& chainman = EnsureChainman(node);

    CScript coinbase_output_script = GetScriptForDestination(destination);

    return generateBlocks(chainman, miner, coinbase_output_script, num_blocks, max_tries);
},
    };
}

static RPCHelpMan generateblock()
{
    return RPCHelpMan{"generateblock",
        "Mine a set of ordered transactions to a specified address or descriptor and return the block hash.",
        {
            {"output", RPCArg::Type::STR, RPCArg::Optional::NO, "The address or descriptor to send the newly generated bitcoin to."},
            {"transactions", RPCArg::Type::ARR, RPCArg::Optional::NO, "An array of hex strings which are either txids or raw transactions.\n"
                "Txids must reference transactions currently in the mempool.\n"
                "All transactions must be valid and in valid order, otherwise the block will be rejected.",
                {
                    {"rawtx/txid", RPCArg::Type::STR_HEX, RPCArg::Optional::OMITTED, ""},
                },
            },
            {"submit", RPCArg::Type::BOOL, RPCArg::Default{true}, "Whether to submit the block before the RPC call returns or to return it as hex."},
        },
        RPCResult{
            RPCResult::Type::OBJ, "", "",
            {
                {RPCResult::Type::STR_HEX, "hash", "hash of generated block"},
                {RPCResult::Type::STR_HEX, "hex", /*optional=*/true, "hex of generated block, only present when submit=false"},
            }
        },
        RPCExamples{
            "\nGenerate a block to myaddress, with txs rawtx and mempool_txid\n"
            + HelpExampleCli("generateblock", R"("myaddress" '["rawtx", "mempool_txid"]')")
        },
        [&](const RPCHelpMan& self, const JSONRPCRequest& request) -> UniValue
{
    const auto address_or_descriptor = request.params[0].get_str();
    CScript coinbase_output_script;
    std::string error;

    if (!getScriptFromDescriptor(address_or_descriptor, coinbase_output_script, error)) {
        const auto destination = DecodeDestination(address_or_descriptor);
        if (!IsValidDestination(destination)) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Error: Invalid address or descriptor");
        }

        coinbase_output_script = GetScriptForDestination(destination);
    }

    NodeContext& node = EnsureAnyNodeContext(request.context);
    Mining& miner = EnsureMining(node);
    const CTxMemPool& mempool = EnsureMemPool(node);

    std::vector<CTransactionRef> txs;
    const auto raw_txs_or_txids = request.params[1].get_array();
    for (size_t i = 0; i < raw_txs_or_txids.size(); i++) {
        const auto& str{raw_txs_or_txids[i].get_str()};

        CMutableTransaction mtx;
        if (auto txid{Txid::FromHex(str)}) {
            const auto tx{mempool.get(*txid)};
            if (!tx) {
                throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, strprintf("Transaction %s not in mempool.", str));
            }

            txs.emplace_back(tx);

        } else if (DecodeHexTx(mtx, str)) {
            txs.push_back(MakeTransactionRef(std::move(mtx)));

        } else {
            throw JSONRPCError(RPC_DESERIALIZATION_ERROR, strprintf("Transaction decode failed for %s. Make sure the tx has at least one input.", str));
        }
    }

    const bool process_new_block{request.params[2].isNull() ? true : request.params[2].get_bool()};
    CBlock block;

    ChainstateManager& chainman = EnsureChainman(node);
    {
        LOCK(chainman.GetMutex());
        {
            std::unique_ptr<BlockTemplate> block_template{miner.createNewBlock({.use_mempool = false, .coinbase_output_script = coinbase_output_script, .include_dummy_extranonce = true}, /*cooldown=*/false)};
            CHECK_NONFATAL(block_template);

            block = block_template->getBlock();
        }

        CHECK_NONFATAL(block.vtx.size() == 1);

        // Add transactions
        block.vtx.insert(block.vtx.end(), txs.begin(), txs.end());
        RegenerateCommitments(block, chainman);

        if (BlockValidationState state{TestBlockValidity(chainman.ActiveChainstate(), block, /*check_pow=*/false, /*check_merkle_root=*/false)}; !state.IsValid()) {
            throw JSONRPCError(RPC_VERIFY_ERROR, strprintf("TestBlockValidity failed: %s", state.ToString()));
        }
    }

    std::shared_ptr<const CBlock> block_out;
    uint64_t max_tries{DEFAULT_MAX_TRIES};

    RandomXMiningContext mining_context;
    if (!GenerateBlock(chainman, std::move(block), max_tries, block_out, process_new_block, mining_context) || !block_out) {
        throw JSONRPCError(RPC_MISC_ERROR, "Failed to make block.");
    }

    UniValue obj(UniValue::VOBJ);
    obj.pushKV("hash", block_out->GetHash().GetHex());
    if (!process_new_block) {
        DataStream block_ser;
        block_ser << TX_WITH_WITNESS(*block_out);
        obj.pushKV("hex", HexStr(block_ser));
    }
    return obj;
},
    };
}

static RPCHelpMan getmininginfo()
{
    return RPCHelpMan{
        "getmininginfo",
        "Returns a json object containing mining-related information.",
                {},
                RPCResult{
                    RPCResult::Type::OBJ, "", "",
                    {
                        {RPCResult::Type::NUM, "blocks", "The current block"},
                        {RPCResult::Type::NUM, "currentblockweight", /*optional=*/true, "The block weight (including reserved weight for block header, txs count and coinbase tx) of the last assembled block (only present if a block was ever assembled)"},
                        {RPCResult::Type::NUM, "currentblocktx", /*optional=*/true, "The number of block transactions (excluding coinbase) of the last assembled block (only present if a block was ever assembled)"},
                        {RPCResult::Type::STR_HEX, "bits", "The current nBits, compact representation of the block difficulty target"},
                        {RPCResult::Type::NUM, "difficulty", "The current difficulty"},
                        {RPCResult::Type::STR_HEX, "target", "The current target"},
                        {RPCResult::Type::NUM, "networkhashps", "The network hashes per second"},
                        {RPCResult::Type::NUM, "pooledtx", "The size of the mempool"},
                        {RPCResult::Type::STR_AMOUNT, "blockmintxfee", "Minimum feerate of packages selected for block inclusion in " + CURRENCY_UNIT + "/kvB"},
                        {RPCResult::Type::STR, "chain", "current network name (" LIST_CHAIN_NAMES ")"},
                        {RPCResult::Type::STR_HEX, "signet_challenge", /*optional=*/true, "The block challenge (aka. block script), in hexadecimal (only present if the current network is a signet)"},
                        {RPCResult::Type::OBJ, "next", "The next block",
                        {
                            {RPCResult::Type::NUM, "height", "The next height"},
                            {RPCResult::Type::STR_HEX, "bits", "The next target nBits"},
                            {RPCResult::Type::NUM, "difficulty", "The next difficulty"},
                            {RPCResult::Type::STR_HEX, "target", "The next target"}
                        }},
                        (IsDeprecatedRPCEnabled("warnings") ?
                            RPCResult{RPCResult::Type::STR, "warnings", "any network and blockchain warnings (DEPRECATED)"} :
                            RPCResult{RPCResult::Type::ARR, "warnings", "any network and blockchain warnings (run with `-deprecatedrpc=warnings` to return the latest warning as a single string)",
                            {
                                {RPCResult::Type::STR, "", "warning"},
                            }
                            }
                        ),
                    }},
                RPCExamples{
                    HelpExampleCli("getmininginfo", "")
            + HelpExampleRpc("getmininginfo", "")
                },
        [&](const RPCHelpMan& self, const JSONRPCRequest& request) -> UniValue
{
    NodeContext& node = EnsureAnyNodeContext(request.context);
    const CTxMemPool& mempool = EnsureMemPool(node);
    ChainstateManager& chainman = EnsureChainman(node);
    LOCK(cs_main);
    const CChain& active_chain = chainman.ActiveChain();
    CBlockIndex& tip{*CHECK_NONFATAL(active_chain.Tip())};

    UniValue obj(UniValue::VOBJ);
    obj.pushKV("blocks",           active_chain.Height());
    if (BlockAssembler::m_last_block_weight) obj.pushKV("currentblockweight", *BlockAssembler::m_last_block_weight);
    if (BlockAssembler::m_last_block_num_txs) obj.pushKV("currentblocktx", *BlockAssembler::m_last_block_num_txs);
    obj.pushKV("bits", strprintf("%08x", tip.nBits));
    obj.pushKV("difficulty", GetDifficulty(tip));
    obj.pushKV("target", GetTarget(tip, chainman.GetConsensus().powLimit).GetHex());
    obj.pushKV("networkhashps",    getnetworkhashps().HandleRequest(request));
    obj.pushKV("pooledtx", mempool.size());
    BlockAssembler::Options assembler_options;
    ApplyArgsManOptions(*node.args, assembler_options);
    obj.pushKV("blockmintxfee", ValueFromAmount(assembler_options.blockMinFeeRate.GetFeePerK()));
    obj.pushKV("chain", chainman.GetParams().GetChainTypeString());

    UniValue next(UniValue::VOBJ);
    CBlockIndex next_index;
    NextEmptyBlockIndex(tip, chainman.GetConsensus(), next_index);

    next.pushKV("height", next_index.nHeight);
    next.pushKV("bits", strprintf("%08x", next_index.nBits));
    next.pushKV("difficulty", GetDifficulty(next_index));
    next.pushKV("target", GetTarget(next_index, chainman.GetConsensus().powLimit).GetHex());
    obj.pushKV("next", next);

    if (chainman.GetParams().GetChainType() == ChainType::SIGNET) {
        const std::vector<uint8_t>& signet_challenge =
            chainman.GetConsensus().signet_challenge;
        obj.pushKV("signet_challenge", HexStr(signet_challenge));
    }
    obj.pushKV("warnings", node::GetWarningsForRpc(*CHECK_NONFATAL(node.warnings), IsDeprecatedRPCEnabled("warnings")));
    return obj;
},
    };
}


// NOTE: Unlike wallet RPC (which use BTC values), mining RPCs follow GBT (BIP 22) in using satoshi amounts
static RPCHelpMan prioritisetransaction()
{
    return RPCHelpMan{"prioritisetransaction",
                "Accepts the transaction into mined blocks at a higher (or lower) priority\n",
                {
                    {"txid", RPCArg::Type::STR_HEX, RPCArg::Optional::NO, "The transaction id."},
                    {"dummy", RPCArg::Type::NUM, RPCArg::Optional::OMITTED, "API-Compatibility for previous API. Must be zero or null.\n"
            "                  DEPRECATED. For forward compatibility use named arguments and omit this parameter."},
                    {"fee_delta", RPCArg::Type::NUM, RPCArg::Optional::NO, "The fee value (in Prince) to add (or subtract, if negative).\n"
            "                  Note, that this value is not a fee rate. It is a value to modify absolute fee of the TX.\n"
            "                  The fee is not actually paid, only the algorithm for selecting transactions into a block\n"
            "                  considers the transaction as it would have paid a higher (or lower) fee."},
                },
                RPCResult{
                    RPCResult::Type::BOOL, "", "Returns true"},
                RPCExamples{
                    HelpExampleCli("prioritisetransaction", "\"txid\" 0.0 10000")
            + HelpExampleRpc("prioritisetransaction", "\"txid\", 0.0, 10000")
                },
        [&](const RPCHelpMan& self, const JSONRPCRequest& request) -> UniValue
{
    LOCK(cs_main);

    auto txid{Txid::FromUint256(ParseHashV(request.params[0], "txid"))};
    const auto dummy{self.MaybeArg<double>("dummy")};
    CAmount nAmount = request.params[2].getInt<int64_t>();

    if (dummy && *dummy != 0) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Priority is no longer supported, dummy argument to prioritisetransaction must be 0.");
    }

    CTxMemPool& mempool = EnsureAnyMemPool(request.context);

    // Non-0 fee dust transactions are not allowed for entry, and modification not allowed afterwards
    const auto& tx = mempool.get(txid);
    if (mempool.m_opts.require_standard && tx && !GetDust(*tx, mempool.m_opts.dust_relay_feerate).empty()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Priority is not supported for transactions with dust outputs.");
    }

    mempool.PrioritiseTransaction(txid, nAmount);
    return true;
},
    };
}

static RPCHelpMan getprioritisedtransactions()
{
    return RPCHelpMan{"getprioritisedtransactions",
        "Returns a map of all user-created (see prioritisetransaction) fee deltas by txid, and whether the tx is present in mempool.",
        {},
        RPCResult{
            RPCResult::Type::OBJ_DYN, "", "prioritisation keyed by txid",
            {
                {RPCResult::Type::OBJ, "<transactionid>", "", {
                    {RPCResult::Type::NUM, "fee_delta", "transaction fee delta in Prince"},
                    {RPCResult::Type::BOOL, "in_mempool", "whether this transaction is currently in mempool"},
                    {RPCResult::Type::NUM, "modified_fee", /*optional=*/true, "modified fee in Prince. Only returned if in_mempool=true"},
                }}
            },
        },
        RPCExamples{
            HelpExampleCli("getprioritisedtransactions", "")
            + HelpExampleRpc("getprioritisedtransactions", "")
        },
        [&](const RPCHelpMan& self, const JSONRPCRequest& request) -> UniValue
        {
            NodeContext& node = EnsureAnyNodeContext(request.context);
            CTxMemPool& mempool = EnsureMemPool(node);
            UniValue rpc_result{UniValue::VOBJ};
            for (const auto& delta_info : mempool.GetPrioritisedTransactions()) {
                UniValue result_inner{UniValue::VOBJ};
                result_inner.pushKV("fee_delta", delta_info.delta);
                result_inner.pushKV("in_mempool", delta_info.in_mempool);
                if (delta_info.in_mempool) {
                    result_inner.pushKV("modified_fee", *delta_info.modified_fee);
                }
                rpc_result.pushKV(delta_info.txid.GetHex(), std::move(result_inner));
            }
            return rpc_result;
        },
    };
}


// NOTE: Assumes a conclusive result; if result is inconclusive, it must be handled by caller
static UniValue BIP22ValidationResult(const BlockValidationState& state)
{
    if (state.IsValid())
        return UniValue::VNULL;

    if (state.IsError())
        throw JSONRPCError(RPC_VERIFY_ERROR, state.ToString());
    if (state.IsInvalid())
    {
        std::string strRejectReason = state.GetRejectReason();
        if (strRejectReason.empty())
            return "rejected";
        return strRejectReason;
    }
    // Should be impossible
    return "valid?";
}

// Prefix rule name with ! if not optional, see BIP9
static std::string gbt_rule_value(const std::string& name, bool gbt_optional_rule)
{
    std::string s{name};
    if (!gbt_optional_rule) {
        s.insert(s.begin(), '!');
    }
    return s;
}

static RPCHelpMan getblocktemplate()
{
    return RPCHelpMan{
        "getblocktemplate",
        "If the request parameters include a 'mode' key, that is used to explicitly select between the default 'template' request or a 'proposal'.\n"
        "It returns data needed to construct a block to work on.\n"
        "For full specification, see BIPs 22, 23, 9, and 145:\n"
        "    https://github.com/bitcoin/bips/blob/master/bip-0022.mediawiki\n"
        "    https://github.com/bitcoin/bips/blob/master/bip-0023.mediawiki\n"
        "    https://github.com/bitcoin/bips/blob/master/bip-0009.mediawiki#getblocktemplate_changes\n"
        "    https://github.com/bitcoin/bips/blob/master/bip-0145.mediawiki\n",
        {
            {"template_request", RPCArg::Type::OBJ, RPCArg::Optional::NO, "Format of the template",
            {
                {"mode", RPCArg::Type::STR, /* treat as named arg */ RPCArg::Optional::OMITTED, "This must be set to \"template\", \"proposal\" (see BIP 23), or omitted"},
                {"capabilities", RPCArg::Type::ARR, /* treat as named arg */ RPCArg::Optional::OMITTED, "A list of strings",
                {
                    {"str", RPCArg::Type::STR, RPCArg::Optional::OMITTED, "client side supported feature, 'longpoll', 'coinbasevalue', 'proposal', 'serverlist', 'workid'"},
                }},
                {"rules", RPCArg::Type::ARR, RPCArg::Optional::NO, "A list of strings",
                {
                    {"segwit", RPCArg::Type::STR, RPCArg::Optional::NO, "(literal) indicates client side segwit support"},
                    {"str", RPCArg::Type::STR, RPCArg::Optional::OMITTED, "other client side supported softfork deployment"},
                }},
                {"longpollid", RPCArg::Type::STR, RPCArg::Optional::OMITTED, "delay processing request until the result would vary significantly from the \"longpollid\" of a prior template"},
                {"data", RPCArg::Type::STR_HEX, RPCArg::Optional::OMITTED, "proposed block data to check, encoded in hexadecimal; valid only for mode=\"proposal\""},
            },
            },
        },
        {
            RPCResult{"If the proposal was accepted with mode=='proposal'", RPCResult::Type::NONE, "", ""},
            RPCResult{"If the proposal was not accepted with mode=='proposal'", RPCResult::Type::STR, "", "According to BIP22"},
            RPCResult{"Otherwise", RPCResult::Type::OBJ, "", "",
            {
                {RPCResult::Type::NUM, "version", "The preferred block version"},
                {RPCResult::Type::ARR, "rules", "specific block rules that are to be enforced",
                {
                    {RPCResult::Type::STR, "", "name of a rule the client must understand to some extent; see BIP 9 for format"},
                }},
                {RPCResult::Type::OBJ_DYN, "vbavailable", "set of pending, supported versionbit (BIP 9) softfork deployments",
                {
                    {RPCResult::Type::NUM, "rulename", "identifies the bit number as indicating acceptance and readiness for the named softfork rule"},
                }},
                {RPCResult::Type::ARR, "capabilities", "",
                {
                    {RPCResult::Type::STR, "value", "A supported feature, for example 'proposal'"},
                }},
                {RPCResult::Type::NUM, "vbrequired", "bit mask of versionbits the server requires set in submissions"},
                {RPCResult::Type::STR, "previousblockhash", "The hash of current highest block"},
                {RPCResult::Type::ARR, "transactions", "contents of non-coinbase transactions that should be included in the next block",
                {
                    {RPCResult::Type::OBJ, "", "",
                    {
                        {RPCResult::Type::STR_HEX, "data", "transaction data encoded in hexadecimal (byte-for-byte)"},
                        {RPCResult::Type::STR_HEX, "txid", "transaction hash excluding witness data, shown in byte-reversed hex"},
                        {RPCResult::Type::STR_HEX, "hash", "transaction hash including witness data, shown in byte-reversed hex"},
                        {RPCResult::Type::ARR, "depends", "array of numbers",
                        {
                            {RPCResult::Type::NUM, "", "transactions before this one (by 1-based index in 'transactions' list) that must be present in the final block if this one is"},
                        }},
                        {RPCResult::Type::NUM, "fee", "difference in value between transaction inputs and outputs (in Prince); for coinbase transactions, this is a negative Number of the total collected block fees (ie, not including the block subsidy); if key is not present, fee is unknown and clients MUST NOT assume there isn't one"},
                        {RPCResult::Type::NUM, "sigops", "total SigOps cost, as counted for purposes of block limits; if key is not present, sigop cost is unknown and clients MUST NOT assume it is zero"},
                        {RPCResult::Type::NUM, "weight", "total transaction weight, as counted for purposes of block limits"},
                    }},
                }},
                {RPCResult::Type::OBJ_DYN, "coinbaseaux", "data that should be included in the coinbase's scriptSig content",
                {
                    {RPCResult::Type::STR_HEX, "key", "values must be in the coinbase (keys may be ignored)"},
                }},
                {RPCResult::Type::NUM, "coinbasevalue", "Miner reward and transaction fees in Prince"},
                {RPCResult::Type::STR, "longpollid", "an id to include with a request to longpoll on an update to this template"},
                {RPCResult::Type::STR, "target", "The hash target"},
                {RPCResult::Type::NUM_TIME, "mintime", "The minimum timestamp appropriate for the next block time, expressed in " + UNIX_EPOCH_TIME + ". Adjusted for the proposed BIP94 timewarp rule."},
                {RPCResult::Type::ARR, "mutable", "list of ways the block template may be changed",
                {
                    {RPCResult::Type::STR, "value", "A way the block template may be changed, e.g. 'time', 'transactions', 'prevblock'"},
                }},
                {RPCResult::Type::STR_HEX, "noncerange", "A range of valid nonces"},
                {RPCResult::Type::NUM, "sigoplimit", "limit of sigops in blocks"},
                {RPCResult::Type::NUM, "sizelimit", "limit of block size"},
                {RPCResult::Type::NUM, "weightlimit", /*optional=*/true, "limit of block weight"},
                {RPCResult::Type::NUM_TIME, "curtime", "current timestamp in " + UNIX_EPOCH_TIME + ". Adjusted for the proposed BIP94 timewarp rule."},
                {RPCResult::Type::STR, "bits", "compressed target of next block"},
                {RPCResult::Type::NUM, "height", "The height of the next block"},
                {RPCResult::Type::STR_HEX, "signet_challenge", /*optional=*/true, "Only on signet"},
                {RPCResult::Type::STR_HEX, "default_witness_commitment", /*optional=*/true, "a valid witness commitment for the unmodified block template"},
            }},
        },
        RPCExamples{
                    HelpExampleCli("getblocktemplate", "'{\"rules\": [\"segwit\"]}'")
            + HelpExampleRpc("getblocktemplate", "{\"rules\": [\"segwit\"]}")
                },
        [&](const RPCHelpMan& self, const JSONRPCRequest& request) -> UniValue
{
    NodeContext& node = EnsureAnyNodeContext(request.context);
    ChainstateManager& chainman = EnsureChainman(node);
    Mining& miner = EnsureMining(node);

    std::string strMode = "template";
    UniValue lpval = NullUniValue;
    std::set<std::string> setClientRules;
    if (!request.params[0].isNull())
    {
        const UniValue& oparam = request.params[0].get_obj();
        const UniValue& modeval = oparam.find_value("mode");
        if (modeval.isStr())
            strMode = modeval.get_str();
        else if (modeval.isNull())
        {
            /* Do nothing */
        }
        else
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid mode");
        lpval = oparam.find_value("longpollid");

        if (strMode == "proposal")
        {
            const UniValue& dataval = oparam.find_value("data");
            if (!dataval.isStr())
                throw JSONRPCError(RPC_TYPE_ERROR, "Missing data String key for proposal");

            CBlock block;
            if (!DecodeHexBlk(block, dataval.get_str()))
                throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Block decode failed");

            uint256 hash = block.GetHash();
            LOCK(cs_main);
            const CBlockIndex* pindex = chainman.m_blockman.LookupBlockIndex(hash);
            if (pindex) {
                if (pindex->IsValid(BLOCK_VALID_SCRIPTS))
                    return "duplicate";
                if (pindex->nStatus & BLOCK_FAILED_VALID)
                    return "duplicate-invalid";
                return "duplicate-inconclusive";
            }

            return BIP22ValidationResult(TestBlockValidity(chainman.ActiveChainstate(), block, /*check_pow=*/false, /*check_merkle_root=*/true));
        }

        const UniValue& aClientRules = oparam.find_value("rules");
        if (aClientRules.isArray()) {
            for (unsigned int i = 0; i < aClientRules.size(); ++i) {
                const UniValue& v = aClientRules[i];
                setClientRules.insert(v.get_str());
            }
        }
    }

    if (strMode != "template")
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid mode");

    if (!miner.isTestChain()) {
        const CConnman& connman = EnsureConnman(node);
        if (connman.GetNodeCount(ConnectionDirection::Both) == 0) {
            throw JSONRPCError(RPC_CLIENT_NOT_CONNECTED, CLIENT_NAME " is not connected!");
        }

        if (miner.isInitialBlockDownload()) {
            throw JSONRPCError(RPC_CLIENT_IN_INITIAL_DOWNLOAD, CLIENT_NAME " is in initial sync and waiting for blocks...");
        }
    }

    static unsigned int nTransactionsUpdatedLast;
    const CTxMemPool& mempool = EnsureMemPool(node);

    WAIT_LOCK(cs_main, cs_main_lock);
    uint256 tip{CHECK_NONFATAL(miner.getTip()).value().hash};

    // Long Polling (BIP22)
    if (!lpval.isNull()) {
        /**
         * Wait to respond until either the best block changes, OR there are more
         * transactions.
         *
         * The check for new transactions first happens after 1 minute and
         * subsequently every 10 seconds. BIP22 does not require this particular interval.
         * On mainnet the mempool changes frequently enough that in practice this RPC
         * returns after 60 seconds, or sooner if the best block changes.
         *
         * getblocktemplate is unlikely to be called by bitcoin-cli, so
         * -rpcclienttimeout is not a concern. BIP22 recommends a long request timeout.
         *
         * The longpollid is assumed to be a tip hash if it has the right format.
         */
        uint256 hashWatchedChain;
        unsigned int nTransactionsUpdatedLastLP;

        if (lpval.isStr())
        {
            // Format: <hashBestChain><nTransactionsUpdatedLast>
            const std::string& lpstr = lpval.get_str();

            // Assume the longpollid is a block hash. If it's not then we return
            // early below.
            hashWatchedChain = ParseHashV(lpstr.substr(0, 64), "longpollid");
            nTransactionsUpdatedLastLP = LocaleIndependentAtoi<int64_t>(lpstr.substr(64));
        }
        else
        {
            // NOTE: Spec does not specify behaviour for non-string longpollid, but this makes testing easier
            hashWatchedChain = tip;
            nTransactionsUpdatedLastLP = nTransactionsUpdatedLast;
        }

        // Release lock while waiting
        {
            REVERSE_LOCK(cs_main_lock, cs_main);
            MillisecondsDouble checktxtime{std::chrono::minutes(1)};
            while (IsRPCRunning()) {
                // If hashWatchedChain is not a real block hash, this will
                // return immediately.
                std::optional<BlockRef> maybe_tip{miner.waitTipChanged(hashWatchedChain, checktxtime)};
                // Node is shutting down
                if (!maybe_tip) break;
                tip = maybe_tip->hash;
                if (tip != hashWatchedChain) break;

                // Check transactions for update without holding the mempool
                // lock to avoid deadlocks.
                if (mempool.GetTransactionsUpdated() != nTransactionsUpdatedLastLP) {
                    break;
                }
                checktxtime = std::chrono::seconds(10);
            }
        }
        tip = CHECK_NONFATAL(miner.getTip()).value().hash;

        if (!IsRPCRunning())
            throw JSONRPCError(RPC_CLIENT_NOT_CONNECTED, "Shutting down");
        // TODO: Maybe recheck connections/IBD and (if something wrong) send an expires-immediately template to stop miners?
    }

    const Consensus::Params& consensusParams = chainman.GetParams().GetConsensus();

    // GBT must be called with 'signet' set in the rules for signet chains
    if (consensusParams.signet_blocks && !setClientRules.contains("signet")) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "getblocktemplate must be called with the signet rule set (call with {\"rules\": [\"segwit\", \"signet\"]})");
    }

    // GBT must be called with 'segwit' set in the rules
    if (!setClientRules.contains("segwit")) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "getblocktemplate must be called with the segwit rule set (call with {\"rules\": [\"segwit\"]})");
    }

    // Update block
    static CBlockIndex* pindexPrev;
    static int64_t time_start;
    static std::unique_ptr<BlockTemplate> block_template;
    if (!pindexPrev || pindexPrev->GetBlockHash() != tip ||
        (mempool.GetTransactionsUpdated() != nTransactionsUpdatedLast && GetTime() - time_start > 5))
    {
        // Clear pindexPrev so future calls make a new block, despite any failures from here on
        pindexPrev = nullptr;

        // Store the pindexBest used before createNewBlock, to avoid races
        nTransactionsUpdatedLast = mempool.GetTransactionsUpdated();
        CBlockIndex* pindexPrevNew = chainman.m_blockman.LookupBlockIndex(tip);
        time_start = GetTime();

        // Create new block. Opt-out of cooldown mechanism, because it would add
        // a delay to each getblocktemplate call. This differs from typical
        // long-lived IPC usage, where the overhead is paid only when creating
        // the initial template.
        block_template = miner.createNewBlock({.include_dummy_extranonce = true}, /*cooldown=*/false);
        CHECK_NONFATAL(block_template);


        // Need to update only after we know createNewBlock succeeded
        pindexPrev = pindexPrevNew;
    }
    CHECK_NONFATAL(pindexPrev);
    CBlock block{block_template->getBlock()};

    // Update nTime
    UpdateTime(&block, consensusParams, pindexPrev);
    block.nNonce = 0;

    // NOTE: If at some point we support pre-segwit miners post-segwit-activation, this needs to take segwit support into consideration
    const bool fPreSegWit = !DeploymentActiveAfter(pindexPrev, chainman, Consensus::DEPLOYMENT_SEGWIT);

    UniValue aCaps(UniValue::VARR); aCaps.push_back("proposal");

    UniValue transactions(UniValue::VARR);
    std::map<Txid, int64_t> setTxIndex;
    std::vector<CAmount> tx_fees{block_template->getTxFees()};
    std::vector<CAmount> tx_sigops{block_template->getTxSigops()};

    int i = 0;
    for (const auto& it : block.vtx) {
        const CTransaction& tx = *it;
        Txid txHash = tx.GetHash();
        setTxIndex[txHash] = i++;

        if (tx.IsCoinBase())
            continue;

        UniValue entry(UniValue::VOBJ);

        entry.pushKV("data", EncodeHexTx(tx));
        entry.pushKV("txid", txHash.GetHex());
        entry.pushKV("hash", tx.GetWitnessHash().GetHex());

        UniValue deps(UniValue::VARR);
        for (const CTxIn &in : tx.vin)
        {
            if (setTxIndex.contains(in.prevout.hash))
                deps.push_back(setTxIndex[in.prevout.hash]);
        }
        entry.pushKV("depends", std::move(deps));

        int index_in_template = i - 2;
        entry.pushKV("fee", tx_fees.at(index_in_template));
        int64_t nTxSigOps{tx_sigops.at(index_in_template)};
        if (fPreSegWit) {
            CHECK_NONFATAL(nTxSigOps % WITNESS_SCALE_FACTOR == 0);
            nTxSigOps /= WITNESS_SCALE_FACTOR;
        }
        entry.pushKV("sigops", nTxSigOps);
        entry.pushKV("weight", GetTransactionWeight(tx));

        transactions.push_back(std::move(entry));
    }

    UniValue aux(UniValue::VOBJ);

    arith_uint256 hashTarget = arith_uint256().SetCompact(block.nBits);

    UniValue aMutable(UniValue::VARR);
    aMutable.push_back("time");
    aMutable.push_back("transactions");
    aMutable.push_back("prevblock");

    UniValue result(UniValue::VOBJ);
    result.pushKV("capabilities", std::move(aCaps));

    UniValue aRules(UniValue::VARR);
    aRules.push_back("csv");
    if (!fPreSegWit) aRules.push_back("!segwit");
    if (consensusParams.signet_blocks) {
        // indicate to miner that they must understand signet rules
        // when attempting to mine with this template
        aRules.push_back("!signet");
    }

    UniValue vbavailable(UniValue::VOBJ);
    const auto gbtstatus = chainman.m_versionbitscache.GBTStatus(*pindexPrev, consensusParams);

    for (const auto& [name, info] : gbtstatus.signalling) {
        vbavailable.pushKV(gbt_rule_value(name, info.gbt_optional_rule), info.bit);
        if (!info.gbt_optional_rule && !setClientRules.contains(name)) {
            // If the client doesn't support this, don't indicate it in the [default] version
            block.nVersion &= ~info.mask;
        }
    }

    for (const auto& [name, info] : gbtstatus.locked_in) {
        block.nVersion |= info.mask;
        vbavailable.pushKV(gbt_rule_value(name, info.gbt_optional_rule), info.bit);
        if (!info.gbt_optional_rule && !setClientRules.contains(name)) {
            // If the client doesn't support this, don't indicate it in the [default] version
            block.nVersion &= ~info.mask;
        }
    }

    for (const auto& [name, info] : gbtstatus.active) {
        aRules.push_back(gbt_rule_value(name, info.gbt_optional_rule));
        if (!info.gbt_optional_rule && !setClientRules.contains(name)) {
            // Not supported by the client; make sure it's safe to proceed
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Support for '%s' rule requires explicit client support", name));
        }
    }

    result.pushKV("version", block.nVersion);
    result.pushKV("rules", std::move(aRules));
    result.pushKV("vbavailable", std::move(vbavailable));
    result.pushKV("vbrequired", 0);

    result.pushKV("previousblockhash", block.hashPrevBlock.GetHex());
    result.pushKV("transactions", std::move(transactions));
    result.pushKV("coinbaseaux", std::move(aux));
    result.pushKV("coinbasevalue", block.vtx[0]->vout[0].nValue);
    result.pushKV("longpollid", tip.GetHex() + ToString(nTransactionsUpdatedLast));
    result.pushKV("target", hashTarget.GetHex());
    result.pushKV("mintime", GetMinimumTime(pindexPrev, consensusParams.DifficultyAdjustmentInterval()));
    result.pushKV("mutable", std::move(aMutable));
    result.pushKV("noncerange", "00000000ffffffff");
    int64_t nSigOpLimit = MAX_BLOCK_SIGOPS_COST;
    int64_t nSizeLimit = MAX_BLOCK_SERIALIZED_SIZE;
    if (fPreSegWit) {
        CHECK_NONFATAL(nSigOpLimit % WITNESS_SCALE_FACTOR == 0);
        nSigOpLimit /= WITNESS_SCALE_FACTOR;
        CHECK_NONFATAL(nSizeLimit % WITNESS_SCALE_FACTOR == 0);
        nSizeLimit /= WITNESS_SCALE_FACTOR;
    }
    result.pushKV("sigoplimit", nSigOpLimit);
    result.pushKV("sizelimit", nSizeLimit);
    if (!fPreSegWit) {
        result.pushKV("weightlimit", MAX_BLOCK_WEIGHT);
    }
    result.pushKV("curtime", block.GetBlockTime());
    result.pushKV("bits", strprintf("%08x", block.nBits));
    result.pushKV("height", pindexPrev->nHeight + 1);

    if (consensusParams.signet_blocks) {
        result.pushKV("signet_challenge", HexStr(consensusParams.signet_challenge));
    }

    const int witness_index = GetWitnessCommitmentIndex(block);
    if (witness_index != NO_WITNESS_COMMITMENT) {
        result.pushKV("default_witness_commitment",
            HexStr(block.vtx[0]->vout.at(witness_index).scriptPubKey));
    }

    return result;
},
    };
}

class submitblock_StateCatcher final : public CValidationInterface
{
public:
    uint256 hash;
    bool found{false};
    BlockValidationState state;

    explicit submitblock_StateCatcher(const uint256 &hashIn) : hash(hashIn), state() {}

protected:
    void BlockChecked(const std::shared_ptr<const CBlock>& block, const BlockValidationState& stateIn) override
    {
        if (block->GetHash() != hash) return;
        found = true;
        state = stateIn;
    }
};

static RPCHelpMan submitblock()
{
    // We allow 2 arguments for compliance with BIP22. Argument 2 is ignored.
    return RPCHelpMan{
        "submitblock",
        "Attempts to submit new block to network.\n"
        "See https://en.bitcoin.it/wiki/BIP_0022 for full specification.\n",
        {
            {"hexdata", RPCArg::Type::STR_HEX, RPCArg::Optional::NO, "the hex-encoded block data to submit"},
            {"dummy", RPCArg::Type::STR, RPCArg::DefaultHint{"ignored"}, "dummy value, for compatibility with BIP22. This value is ignored."},
        },
        {
            RPCResult{"If the block was accepted", RPCResult::Type::NONE, "", ""},
            RPCResult{"Otherwise", RPCResult::Type::STR, "", "According to BIP22"},
        },
        RPCExamples{
                    HelpExampleCli("submitblock", "\"mydata\"")
            + HelpExampleRpc("submitblock", "\"mydata\"")
                },
        [&](const RPCHelpMan& self, const JSONRPCRequest& request) -> UniValue
{
    std::shared_ptr<CBlock> blockptr = std::make_shared<CBlock>();
    CBlock& block = *blockptr;
    if (!DecodeHexBlk(block, request.params[0].get_str())) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Block decode failed");
    }

    ChainstateManager& chainman = EnsureAnyChainman(request.context);
    {
        LOCK(cs_main);
        const CBlockIndex* pindex = chainman.m_blockman.LookupBlockIndex(block.hashPrevBlock);
        if (pindex) {
            chainman.UpdateUncommittedBlockStructures(block, pindex);
        }
    }

    bool new_block;
    auto sc = std::make_shared<submitblock_StateCatcher>(block.GetHash());
    CHECK_NONFATAL(chainman.m_options.signals)->RegisterSharedValidationInterface(sc);
    bool accepted = chainman.ProcessNewBlock(blockptr, /*force_processing=*/true, /*min_pow_checked=*/true, /*new_block=*/&new_block);
    CHECK_NONFATAL(chainman.m_options.signals)->UnregisterSharedValidationInterface(sc);
    if (!new_block && accepted) {
        return "duplicate";
    }
    if (!sc->found) {
        return "inconclusive";
    }
    return BIP22ValidationResult(sc->state);
},
    };
}

static RPCHelpMan submitheader()
{
    return RPCHelpMan{
        "submitheader",
        "Decode the given hexdata as a header and submit it as a candidate chain tip if valid."
                "\nThrows when the header is invalid.\n",
                {
                    {"hexdata", RPCArg::Type::STR_HEX, RPCArg::Optional::NO, "the hex-encoded block header data"},
                },
                RPCResult{
                    RPCResult::Type::NONE, "", "None"},
                RPCExamples{
                    HelpExampleCli("submitheader", "\"aabbcc\"") +
                    HelpExampleRpc("submitheader", "\"aabbcc\"")
                },
        [&](const RPCHelpMan& self, const JSONRPCRequest& request) -> UniValue
{
    CBlockHeader h;
    if (!DecodeHexBlockHeader(h, request.params[0].get_str())) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Block header decode failed");
    }
    ChainstateManager& chainman = EnsureAnyChainman(request.context);
    {
        LOCK(cs_main);
        if (!chainman.m_blockman.LookupBlockIndex(h.hashPrevBlock)) {
            throw JSONRPCError(RPC_VERIFY_ERROR, "Must submit previous header (" + h.hashPrevBlock.GetHex() + ") first");
        }
    }

    BlockValidationState state;
    chainman.ProcessNewBlockHeaders({{h}}, /*min_pow_checked=*/true, state);
    if (state.IsValid()) return UniValue::VNULL;
    if (state.IsError()) {
        throw JSONRPCError(RPC_VERIFY_ERROR, state.ToString());
    }
    throw JSONRPCError(RPC_VERIFY_ERROR, state.GetRejectReason());
},
    };
}

// Deliberately public scalar-one fixture, restricted to isolated regtest.
// Not a wallet API, production staking scheduler, or real asset key.
static RPCHelpMan getqualificationstakedescriptor()
{
    return RPCHelpMan{"getqualificationstakedescriptor",
        "Reserve a fresh wallet-owned P2PK descriptor for isolated Uminta staking qualification. No private key is returned.",
        {{"wallet_name",RPCArg::Type::STR,RPCArg::Optional::NO,"Loaded local signing wallet"}},
        RPCResult{RPCResult::Type::STR,"","Public P2PK descriptor with checksum"},
        RPCExamples{HelpExampleCli("getqualificationstakedescriptor","qualification-wallet")},
        [&](const RPCHelpMan&,const JSONRPCRequest& request)->UniValue {
            auto& node=EnsureAnyNodeContext(request.context);
            if (!xnuva::founding::OperationalRegtestPolicy(EnsureChainman(node).GetConsensus()))
                throw JSONRPCError(RPC_MISC_ERROR,"Qualification only");
            if (!node.wallet_loader) throw JSONRPCError(RPC_WALLET_ERROR,"Wallet loader unavailable");
            for (auto& wallet:node.wallet_loader->getWallets()) {
                if (wallet->getWalletName()!=request.params[0].get_str()) continue;
                const auto descriptor=wallet->getNewFoundingStakeDescriptor();
                if (!descriptor) throw JSONRPCError(RPC_WALLET_ERROR,"Unlocked local descriptor wallet required");
                return UniValue(*descriptor);
            }
            throw JSONRPCError(RPC_WALLET_ERROR,"Named wallet unavailable");
        }};
}

static RPCHelpMan CreateStakeRPC(bool production)
{
    const std::string method=production?"createproductionstake":"createqualificationstake";
    return RPCHelpMan{method,
        production?"Construct a current-slot stake from a named local wallet. Height must be zero. Does not submit.":"Construct a signed isolated Uminta regtest stake block from a mature P2PK output. Height zero selects a wallet-owned eligible output. Does not submit it.",
        {{"kernel_height",RPCArg::Type::NUM,RPCArg::Optional::NO,"Height of mature P2PK coinbase, or zero for wallet selection"},
         {"wallet_name",RPCArg::Type::STR,RPCArg::Optional::OMITTED,"Loaded wallet for local signing; omit for historical fixture only"},
         {"current_slot",RPCArg::Type::BOOL,RPCArg::Default{false},"Search only the current aligned slot; automatic named-wallet mode only"}},
        RPCResult{RPCResult::Type::OBJ,"","",{
            {RPCResult::Type::STR_HEX,"hash","Candidate block identifier"},
            {RPCResult::Type::STR_HEX,"header","Header-only encoding (not admissible)"},
            {RPCResult::Type::STR_HEX,"hex","Full signed block encoding"},
            {RPCResult::Type::STR_HEX,"kernel_txid","Selected staking transaction"},
            {RPCResult::Type::NUM,"kernel_vout","Selected output index"},
            {RPCResult::Type::NUM,"kernel_height","Selected output origin height"},
            {RPCResult::Type::STR_HEX,"stake_txid","Coinstake transaction"}
        }},
        RPCExamples{HelpExampleCli(method,production?"0 wallet true":"1")},
        [production](const RPCHelpMan& self,const JSONRPCRequest& request)->UniValue {
            auto& node=EnsureAnyNodeContext(request.context);
            auto& chainman=EnsureChainman(node);
            std::unique_ptr<interfaces::Wallet> wallet_signer;
            if (!request.params[1].isNull()) {
                if (!node.wallet_loader) throw JSONRPCError(RPC_WALLET_ERROR,"Wallet loader unavailable");
                for (auto& wallet:node.wallet_loader->getWallets())
                    if (wallet->getWalletName()==request.params[1].get_str()) {wallet_signer=std::move(wallet);break;}
                if (!wallet_signer || wallet_signer->isLocked() || wallet_signer->privateKeysDisabled() || wallet_signer->hasExternalSigner())
                    throw JSONRPCError(RPC_WALLET_ERROR,"Unlocked local signing wallet required");
            }
            using namespace xnuva::founding;
            const auto policy=production?node::ProductionStakingPolicy(node):OperationalRegtestPolicy(chainman.GetConsensus());
            const int origin_height=self.Arg<int>("kernel_height");
            const bool current_slot=self.Arg<bool>("current_slot");
            if (production && (!wallet_signer || origin_height!=0 || !current_slot))
                throw JSONRPCError(RPC_INVALID_PARAMETER,"Production requires named wallet and current-slot automatic selection");
            if (!policy || origin_height<0 || (origin_height==0 && !wallet_signer) || (current_slot && origin_height!=0))
                throw JSONRPCError(RPC_INVALID_PARAMETER,"Isolated staking qualification and named wallet required for automatic selection");
            // Take the wallet snapshot outside cs_main. Never use wallet balances
            // as consensus provenance; recheck each output against the parent UTXO view.
            std::vector<COutPoint> candidates;
            if (origin_height==0) {
                for (const auto& group : wallet_signer->listCoins()) {
                    for (const auto& entry : group.second) {
                        const auto& [outpoint, output]=entry;
                        const auto& script=output.txout.scriptPubKey;
                        if (!output.is_spent && output.depth_in_main_chain>=STAKE_MATURITY_BLOCKS &&
                            script.size()==35 && script[0]==33 && script[34]==OP_CHECKSIG &&
                            !wallet_signer->isLockedCoin(outpoint)) candidates.push_back(outpoint);
                    }
                }
                std::sort(candidates.begin(),candidates.end());
                candidates.erase(std::unique(candidates.begin(),candidates.end()),candidates.end());
            }
            LOCK(cs_main);
            auto* parent=chainman.ActiveChain().Tip();
            if (!parent || origin_height>parent->nHeight)
                throw JSONRPCError(RPC_INVALID_PARAMETER,"Isolated mature staking fixture required");
            auto& coins=chainman.ActiveChainstate().CoinsTip();
            if (origin_height>0) {
                if (int64_t{parent->nHeight}+1-origin_height<STAKE_MATURITY_BLOCKS)
                    throw JSONRPCError(RPC_INVALID_PARAMETER,"Isolated mature staking fixture required");
                const auto* source_index=parent->GetAncestor(origin_height);
                CBlock source;
                if (!source_index || !chainman.m_blockman.ReadBlock(source,*source_index) || source.vtx.empty())
                    throw JSONRPCError(RPC_INTERNAL_ERROR,"Missing fixture origin block");
                candidates.emplace_back(source.vtx[0]->GetHash(),0);
            }
            const auto issued=coins.GetIssuanceAt(parent->GetBlockHash());
            if (!issued) throw JSONRPCError(RPC_INTERNAL_ERROR,"Missing parent issuance");
            const auto bits=NextHybridBits(*policy,*issued,HybridProof::Stake);
            if (!bits) throw JSONRPCError(RPC_INTERNAL_ERROR,"Missing expected stake target");
            auto bytes=[](const uint256& id) {
                xnuva::pos::Hash result{};
                std::copy(id.begin(),id.end(),result.begin());
                return result;
            };
            const int64_t now=TicksSinceEpoch<std::chrono::seconds>(NodeClock::now());
            const int64_t mask=policy->stake_timestamp_mask;
            const int64_t first_time=current_slot ? (now&~mask) :
                ((std::max(now,parent->GetMedianTimePast()+1)+mask)&~mask);
            const int64_t last_time=current_slot ? first_time : now+3600;
            COutPoint kernel_out;
            std::optional<Coin> principal;
            const CBlockIndex* origin=nullptr;
            uint32_t selected_time{0};
            size_t examined{0};
            for (const auto& candidate : candidates) {
                const auto coin=coins.GetCoin(candidate);
                if (!coin || !coin->ValidStakeEligibility() || coin->stake_eligible<MINIMUM_STAKE_ATOMS ||
                    coin->nHeight>static_cast<uint32_t>(parent->nHeight) ||
                    int64_t{parent->nHeight}+1-coin->nHeight<STAKE_MATURITY_BLOCKS ||
                    coin->out.scriptPubKey==policy->reward.development_script) continue;
                const auto& script=coin->out.scriptPubKey;
                if (script.size()!=35 || script[0]!=33 || script[34]!=OP_CHECKSIG) continue;
                if (++examined>4096) break;
                const auto* candidate_origin=parent->GetAncestor(static_cast<int>(coin->nHeight));
                if (!candidate_origin) continue;
                // For live qualification sessions, never generate a future-dated
                // stake. The historical bounded search remains fixture-only.
                for (int64_t time=first_time;time<=last_time;time+=mask+1) {
                    if (time<=parent->GetMedianTimePast()) continue;
                    xnuva::pos::Kernel kernel{bytes(issued->hybrid.modifier),candidate_origin->nTime,
                        bytes(candidate.hash.ToUint256()),candidate.n,static_cast<uint32_t>(time)};
                    if (!StakeKernelMeetsTarget(kernel,*bits,policy->stake_limit,coin->stake_eligible)) continue;
                    kernel_out=candidate;
                    principal=coin;
                    origin=candidate_origin;
                    selected_time=static_cast<uint32_t>(time);
                    break;
                }
                if (principal) break;
            }
            if (!principal || !origin)
                throw JSONRPCError(RPC_INVALID_PARAMETER,"No mature eligible P2PK staking kernel in the selected window");
            CKey key;
            CPubKey pub;
            if (!wallet_signer) {
                if (production) throw JSONRPCError(RPC_WALLET_ERROR,"Production fixture signing forbidden");
                std::array<unsigned char,32> scalar{};
                scalar.back()=1;
                key.Set(scalar.begin(),scalar.end(),true);
                pub=key.GetPubKey();
            }
            if (wallet_signer && principal) {
                const auto& script=principal->out.scriptPubKey;
                if (script.size()!=35 || script[0]!=33 || script[34]!=OP_CHECKSIG)
                    throw JSONRPCError(RPC_INVALID_PARAMETER,"Candidate requires compressed P2PK kernel");
                pub=CPubKey(std::vector<unsigned char>(script.begin()+1,script.begin()+34));
                if (!pub.IsFullyValid()) throw JSONRPCError(RPC_INVALID_PARAMETER,"Invalid kernel public key");
            }
            const CScript producer=CScript()<<std::vector<unsigned char>(pub.begin(),pub.end())<<OP_CHECKSIG;
            auto sign=[&](const uint256& digest,std::vector<unsigned char>& sig) {
                if (!wallet_signer) return key.Sign(digest,sig);
                return wallet_signer->signFoundingStakeForOutput(kernel_out,pub,digest,sig);
            };
            if (!principal || !issued || principal->out.scriptPubKey!=producer ||
                principal->stake_eligible<MINIMUM_STAKE_ATOMS)
                throw JSONRPCError(RPC_INVALID_PARAMETER,"Fixture kernel missing or not eligible");
            CBlock block;
            block.nVersion=static_cast<int32_t>(0x20000000U|STAKE_VERSION_BIT);
            block.hashPrevBlock=parent->GetBlockHash();
            block.nBits=*bits;
            const int height=parent->nHeight+1;
            block.nTime=selected_time;
            CMutableTransaction cb;
            cb.vin.resize(1);cb.vin[0].prevout.SetNull();
            cb.vin[0].scriptSig=CScript()<<height<<OP_0;
            cb.vout.emplace_back(0,CScript()<<OP_RETURN);
            block.vtx.push_back(MakeTransactionRef(cb));
            auto tx=BuildStakeReward(policy->reward,*issued,block,height,0,kernel_out,*principal,producer);
            if (!tx) throw JSONRPCError(RPC_INTERNAL_ERROR,"Stake reward plan failed");
            std::vector<unsigned char> sig;
            if (!sign(SignatureHash(producer,*tx,0,SIGHASH_ALL,principal->out.nValue,SigVersion::BASE),sig))
                throw JSONRPCError(RPC_INTERNAL_ERROR,"Fixture transaction signing failed");
            sig.push_back(SIGHASH_ALL);
            tx->vin[0].scriptSig=CScript()<<sig;
            block.vtx.push_back(MakeTransactionRef(*tx));
            block.hashMerkleRoot=BlockMerkleRoot(block);
            sig.clear();
            if (!sign(block.GetHash(),sig))
                throw JSONRPCError(RPC_INTERNAL_ERROR,"Fixture block signing failed");
            block.stake_signature.assign(sig.begin(),sig.end());
            DataStream header_stream,block_stream;
            header_stream<<static_cast<const CBlockHeader&>(block);
            block_stream<<TX_WITH_WITNESS(block);
            UniValue result(UniValue::VOBJ);
            result.pushKV("hash",block.GetHash().GetHex());
            result.pushKV("header",HexStr(header_stream));
            result.pushKV("hex",HexStr(block_stream));
            result.pushKV("kernel_txid",kernel_out.hash.ToString());
            result.pushKV("kernel_vout",static_cast<uint64_t>(kernel_out.n));
            result.pushKV("kernel_height",origin->nHeight);
            result.pushKV("stake_txid",block.vtx[1]->GetHash().ToString());
            return result;
        }};
}

static RPCHelpMan createqualificationstake() { return CreateStakeRPC(false); }
static RPCHelpMan createproductionstake() { return CreateStakeRPC(true); }

// Explicitly selected local wallet. Never unlock a wallet, accept a passphrase,
// expose a key, or fall back to fixture signing in a headless session.
static bool HeadlessWalletReady(NodeContext& node,const std::string& name,bool protected_mode)
{
    if (!node.wallet_loader) return false;
    for (auto& wallet:node.wallet_loader->getWallets()) {
        if (wallet->getWalletName()==name)
            return !wallet->isLocked() && !wallet->privateKeysDisabled() &&
                !wallet->hasExternalSigner() && (!protected_mode || wallet->hasProtectedRecord());
    }
    return false;
}
static std::function<bool()> HeadlessWalletGuard(NodeContext& node,const std::string& name)
{
    if (node.wallet_loader) for (auto& wallet:node.wallet_loader->getWallets())
        if (wallet->getWalletName()==name) return wallet->localStakingGuard();
    return {};
}
static std::string HeadlessWalletURI(const std::string& name)
{
    constexpr char digits[]="0123456789ABCDEF";
    std::string uri="/wallet/";
    for (unsigned char byte:name) {
        uri.push_back('%');
        uri.push_back(digits[byte>>4]);
        uri.push_back(digits[byte&15]);
    }
    return uri;
}
static UniValue HeadlessStakeRPC(NodeContext& node,const std::string& method,
    const UniValue& args,const std::string& uri={})
{
    JSONRPCRequest req;
    req.context=&node;
    req.strMethod=method;
    req.params=args;
    req.URI=uri;
    return tableRPC.execute(req);
}
static void RunHeadlessStaking(NodeContext& node,std::stop_token stop,
    std::string wallet,bool protected_mode,std::function<bool()> wallet_guard)
{
    struct RunningReset {
        NodeContext& node;
        ~RunningReset() { node.headless_staking_running.store(false); }
    } reset{node};
    int64_t last_slot=-1;
    try {
        const auto uri=HeadlessWalletURI(wallet);
        while (!stop.stop_requested() && !node.headless_staking_shutdown.load() &&
            node.exit_status.load()==EXIT_SUCCESS && IsRPCRunning()) {
            const auto policy=node::ProductionStakingPolicy(node);
            if (!policy || !wallet_guard || !wallet_guard() || !HeadlessWalletReady(node,wallet,protected_mode)) break;
            const int64_t slot=GetTime()/(policy->stake_timestamp_mask+1);
            if (slot!=last_slot) {
                last_slot=slot;
                try {
                    UniValue candidate;
                    if (protected_mode) {
                        const auto inventory=HeadlessStakeRPC(node,"getprotectedwallet",UniValue(UniValue::VARR),uri);
                        if (inventory["coverage"].get_str()!="full-rescan") break;
                        const auto& eligible=inventory["eligible"].getValues();
                        if (!eligible.empty()) {
                            const size_t groups=(eligible.size()+15)/16;
                            const size_t first=16*(static_cast<uint64_t>(slot)%groups);
                            UniValue points(UniValue::VARR),args(UniValue::VARR);
                            for (size_t i=first;i<eligible.size() && i<first+16;++i) points.push_back(eligible[i]);
                            args.push_back(points);
                            candidate=HeadlessStakeRPC(node,"selectprotectedstake",args,uri);
                        }
                    } else {
                        UniValue args(UniValue::VARR);
                        args.push_back(0); args.push_back(wallet); args.push_back(true);
                        candidate=HeadlessStakeRPC(node,"createproductionstake",args);
                    }
                    if (!candidate.isNull() && !stop.stop_requested() &&
                        HeadlessWalletReady(node,wallet,protected_mode) &&
                        node::SubmitFoundingStake(node,candidate["hex"].get_str(),stop,wallet_guard))
                        ++node.headless_staking_accepted;
                } catch (const UniValue& error) {
                    // No eligible kernel is ordinary waiting; other errors stop
                    // the session, rather than retry an unknown wallet failure.
                    if (!error["code"].isNum() || error["code"].getInt<int>()!=RPC_INVALID_PARAMETER) break;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{250});
        }
    } catch (...) {
        // Fail closed. A fresh explicit start is required.
    }
}
static RPCHelpMan startproductionstaking()
{
    return RPCHelpMan{"startproductionstaking","Start one explicit local named-wallet staking session on the enabled production chain. Never unlocks a wallet.",
        {{"wallet_name",RPCArg::Type::STR,RPCArg::Optional::NO,"Loaded local wallet name"},
         {"protected",RPCArg::Type::BOOL,RPCArg::Default{true},"Use the native protected record rather than P2PK kernels"}},
        RPCResult{RPCResult::Type::BOOL,"","Session started"},
        RPCExamples{HelpExampleCli("startproductionstaking","wallet true")},
        [](const RPCHelpMan& self,const JSONRPCRequest& request)->UniValue {
            auto& node=EnsureAnyNodeContext(request.context);
            // Copy the request view before the asynchronous staking worker captures it.
            const std::string wallet{self.Arg<std::string_view>("wallet_name")};
            const bool protected_mode=self.Arg<bool>("protected");
            std::lock_guard lock(node.headless_staking_mutex);
            if (node.headless_staking_shutdown.load() || node.headless_staking_running.load() ||
                !node::ProductionStakingPolicy(node) || !HeadlessWalletReady(node,wallet,protected_mode))
                throw JSONRPCError(RPC_MISC_ERROR,"Production staking not ready or session already running");
            auto wallet_guard=HeadlessWalletGuard(node,wallet);
            if (!wallet_guard || !wallet_guard()) throw JSONRPCError(RPC_WALLET_ERROR,"Wallet admission capability unavailable");
            if (node.headless_staking_thread.joinable()) node.headless_staking_thread.join();
            node.headless_staking_accepted.store(0);
            node.headless_staking_running.store(true);
            try {
                node.headless_staking_thread=std::jthread([&node,wallet,protected_mode,wallet_guard=std::move(wallet_guard)](std::stop_token stop){
                    RunHeadlessStaking(node,stop,wallet,protected_mode,wallet_guard);
                });
            } catch (...) {
                node.headless_staking_running.store(false);
                throw;
            }
            return true;
        }};
}
static RPCHelpMan stopproductionstaking()
{
    return RPCHelpMan{"stopproductionstaking","Request stop and wait for outstanding local headless staking admission to settle.",
        {},RPCResult{RPCResult::Type::NUM,"","Accepted blocks in the session"},
        RPCExamples{HelpExampleCli("stopproductionstaking","")},
        [](const RPCHelpMan&,const JSONRPCRequest& request)->UniValue {
            auto& node=EnsureAnyNodeContext(request.context);
            std::lock_guard lock(node.headless_staking_mutex);
            node.headless_staking_thread.request_stop();
            if (node.headless_staking_thread.joinable()) node.headless_staking_thread.join();
            return node.headless_staking_accepted.load();
        }};
}
static RPCHelpMan getproductionstakingstatus()
{
    return RPCHelpMan{"getproductionstakingstatus","Report local headless staking session status.",
        {},RPCResult{RPCResult::Type::OBJ,"","",{
            {RPCResult::Type::BOOL,"running","Session running"},
            {RPCResult::Type::NUM,"accepted","Accepted blocks"}}},
        RPCExamples{HelpExampleCli("getproductionstakingstatus","")},
        [](const RPCHelpMan&,const JSONRPCRequest& request)->UniValue {
            auto& node=EnsureAnyNodeContext(request.context);
            UniValue result(UniValue::VOBJ);
            result.pushKV("running",node.headless_staking_running.load());
            result.pushKV("accepted",node.headless_staking_accepted.load());
            return result;
        }};
}


#ifdef XNUVA_NATIVE_CPU_MINING
static RPCHelpMan startproductionmining()
{
    return RPCHelpMan{"startproductionmining",
        "Start one explicit local native mainnet CPU mining session. Waits for native readiness without bypassing chain verification. Does not unlock wallets.",
        {{"address",RPCArg::Type::STR,RPCArg::Optional::NO,"Reward address"},
         {"threads",RPCArg::Type::NUM,RPCArg::Optional::NO,"CPU workers (1-16)"}},
        RPCResult{RPCResult::Type::BOOL,"","Session started"},
        RPCExamples{HelpExampleCli("startproductionmining","address 2")},
        [](const RPCHelpMan& self,const JSONRPCRequest& request)->UniValue {
            auto& node=EnsureAnyNodeContext(request.context);
            const auto dest=DecodeDestination(request.params[0].get_str());
            const int threads=self.Arg<int>("threads");
            if (!IsValidDestination(dest) || threads<1 || threads>16)
                throw JSONRPCError(RPC_INVALID_PARAMETER,"Valid reward address and 1-16 threads required");
            std::lock_guard lock(node.headless_mining_mutex);
            if (node.headless_mining_shutdown.load() ||
                (node.headless_mining_session && !node.headless_mining_session->status().finished))
                throw JSONRPCError(RPC_MISC_ERROR,"Node shutting down or native mining session already running");
            node.headless_mining_session.reset();
            try {
                node.headless_mining_session=std::make_shared<node::CpuMiningSession>(
                    node,GetScriptForDestination(dest),static_cast<unsigned>(threads),true);
            } catch (const std::exception& e) {
                throw JSONRPCError(RPC_MISC_ERROR,e.what());
            }
            return true;
        }};
}
static RPCHelpMan stopproductionmining()
{
    return RPCHelpMan{"stopproductionmining",
        "Stop the local native CPU mining session and join all workers before returning.",
        {},RPCResult{RPCResult::Type::NUM,"","Accepted blocks in the session"},
        RPCExamples{HelpExampleCli("stopproductionmining","")},
        [](const RPCHelpMan&,const JSONRPCRequest& request)->UniValue {
            auto& node=EnsureAnyNodeContext(request.context);
            std::lock_guard lock(node.headless_mining_mutex);
            if (!node.headless_mining_session) return 0;
            node.headless_mining_session->stopAndWait();
            return node.headless_mining_session->status().accepted;
        }};
}
static RPCHelpMan getproductionminingstatus()
{
    return RPCHelpMan{"getproductionminingstatus","Report native local CPU mining session status and current readiness.",
        {},RPCResult{RPCResult::Type::OBJ,"","",{
            {RPCResult::Type::STR,"state","Native engine state"},
            {RPCResult::Type::BOOL,"ready","Current native readiness"},
            {RPCResult::Type::BOOL,"finished","Session finished or faulted"},
            {RPCResult::Type::BOOL,"stopping","Stop requested"},
            {RPCResult::Type::STR,"algorithm","Mining algorithm"},
            {RPCResult::Type::NUM,"hashes","Computed hashes"},
            {RPCResult::Type::NUM,"accepted","Accepted blocks"},
            {RPCResult::Type::NUM,"rejected","Rejected blocks"},
            {RPCResult::Type::NUM,"stale","Stale candidates"},
            {RPCResult::Type::STR_AMOUNT,"rewards","Accepted public rewards"}}},
        RPCExamples{HelpExampleCli("getproductionminingstatus","")},
        [](const RPCHelpMan&,const JSONRPCRequest& request)->UniValue {
            auto& node=EnsureAnyNodeContext(request.context);
            std::lock_guard lock(node.headless_mining_mutex);
            node::CpuMiningStatus s;
            s.state="Stopped";
            s.finished=true;
            if (node.headless_mining_session) s=node.headless_mining_session->status();
            UniValue result(UniValue::VOBJ);
            result.pushKV("state",s.state);
            result.pushKV("ready",!node.headless_mining_shutdown.load() && node::CpuMiningReady(node));
            result.pushKV("finished",s.finished);
            result.pushKV("stopping",s.stopping);
            result.pushKV("algorithm",s.algorithm);
            result.pushKV("hashes",s.hashes);
            result.pushKV("accepted",s.accepted);
            result.pushKV("rejected",s.rejected);
            result.pushKV("stale",s.stale);
            result.pushKV("rewards",ValueFromAmount(s.accepted_rewards));
            return result;
        }};
}
static RPCHelpMan qualifycontinuousmining()
{
    return RPCHelpMan{"qualifycontinuousmining","Run the shared GUI CPU mining session for a bounded isolated regtest campaign.",
        {{"address",RPCArg::Type::STR,RPCArg::Optional::NO,"Wallet reward address"},
         {"blocks",RPCArg::Type::NUM,RPCArg::Optional::NO,"Minimum accepted blocks (1-4)"}},
        RPCResult{RPCResult::Type::OBJ,"","",{
            {RPCResult::Type::NUM,"accepted","Accepted blocks"},
            {RPCResult::Type::NUM,"hashes","Computed hashes"},
            {RPCResult::Type::STR_AMOUNT,"rewards","Accepted public reward"},
            {RPCResult::Type::STR,"algorithm","Mining algorithm"}}},
        RPCExamples{HelpExampleCli("qualifycontinuousmining","address 2")},
        [&](const RPCHelpMan& self,const JSONRPCRequest& request)->UniValue {
            auto& node=EnsureAnyNodeContext(request.context);
            if (!xnuva::founding::OperationalRegtestPolicy(EnsureChainman(node).GetConsensus()))
                throw JSONRPCError(RPC_MISC_ERROR,"Qualification only");
            // Required string type already checked by RPC argument validation.
            const auto dest=DecodeDestination(request.params[0].get_str());
            const int blocks=self.Arg<int>("blocks");
            if (!IsValidDestination(dest) || blocks<1 || blocks>4)
                throw JSONRPCError(RPC_INVALID_PARAMETER,"Valid reward address and 1-4 blocks required");
            node::CpuMiningSession session(node,GetScriptForDestination(dest),1);
            using namespace std::chrono_literals;
            const auto end=std::chrono::steady_clock::now()+180s;
            while (std::chrono::steady_clock::now()<end) {
                node.rpc_interruption_point();
                const auto status=session.status();
                if (status.finished || status.accepted>=static_cast<uint64_t>(blocks)) break;
                std::this_thread::sleep_for(100ms);
            }
            session.requestStop();
            while (!session.status().finished && std::chrono::steady_clock::now()<end+30s)
                std::this_thread::sleep_for(100ms);
            const auto status=session.status();
            if (!status.finished || status.accepted<static_cast<uint64_t>(blocks) || !status.hashes || status.accepted_rewards<=0)
                throw JSONRPCError(RPC_MISC_ERROR,"Continuous native CPU session did not meet qualification");
            UniValue result(UniValue::VOBJ);
            result.pushKV("accepted",status.accepted);
            result.pushKV("hashes",status.hashes);
            result.pushKV("rewards",ValueFromAmount(status.accepted_rewards));
            result.pushKV("algorithm",status.algorithm);
            return result;
        }};
}
#endif

void RegisterMiningRPCCommands(CRPCTable& t)
{
    static const CRPCCommand commands[]{
        {"mining", &getnetworkhashps},
        {"mining", &getmininginfo},
        {"mining", &prioritisetransaction},
        {"mining", &getprioritisedtransactions},
        {"mining", &getblocktemplate},
        {"mining", &submitblock},
        {"mining", &submitheader},

        {"mining", &createproductionstake},
        {"mining", &startproductionstaking},
        {"mining", &stopproductionstaking},
        {"mining", &getproductionstakingstatus},
        {"hidden", &createqualificationstake},
        {"hidden", &getqualificationstakedescriptor},
#ifdef XNUVA_NATIVE_CPU_MINING
        {"mining", &startproductionmining},
        {"mining", &stopproductionmining},
        {"mining", &getproductionminingstatus},
        {"hidden", &qualifycontinuousmining},
#endif
        {"hidden", &generatetoaddress},
        {"hidden", &generatetodescriptor},
        {"hidden", &generateblock},
        {"hidden", &generate},
    };
    for (const auto& c : commands) {
        t.appendCommand(c.name, &c);
    }
}

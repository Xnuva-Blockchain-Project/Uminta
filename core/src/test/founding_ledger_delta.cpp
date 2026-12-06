// SPDX-License-Identifier: MIT
// Native LevelDB/cache and reward adapter delta. Synthetic blocks, no node startup.
#include <consensus/founding_reward.h>
#include <consensus/merkle.h>
#include <txdb.h>
#include <util/fs.h>
#include <util/translation.h>
#include <iostream>
#include <stdexcept>

// Match the native test harness's non-GUI translation provider.
const TranslateFn G_TRANSLATION_FUN{nullptr};

using namespace xnuva::founding;
static void Require(bool value, const char* message)
{
    if (!value) throw std::runtime_error(message);
}
static CBlock Work(const uint256& prev, uint32_t nonce, CAmount pub, CAmount dev,
                   const CScript& recipient)
{
    CMutableTransaction cb;
    cb.vin.resize(1);
    cb.vin[0].prevout.SetNull();
    cb.vin[0].scriptSig = CScript() << int64_t{nonce} << OP_0;
    cb.vout.emplace_back(pub, CScript() << OP_TRUE);
    if (dev) cb.vout.emplace_back(dev, recipient);
    CBlock block;
    block.nVersion = 1;
    block.hashPrevBlock = prev;
    block.nNonce = nonce;
    block.nBits = 0x207fffff;
    block.nTime = 1796515201;
    block.vtx.push_back(MakeTransactionRef(std::move(cb)));
    block.hashMerkleRoot = BlockMerkleRoot(block);
    return block;
}
int main(int argc, char** argv)
{
    try {
        Require(argc == 2, "supply fresh test database path");
        const auto path = fs::PathFromString(argv[1]);
        Require(!fs::exists(path), "refuse existing database");
        const DBParams dbparams{.path=path, .cache_bytes=1U<<20, .memory_only=false,
            .wipe_data=false, .obfuscate=true};
        const CScript recipient = CScript() << OP_2;
        const WorkRewardPolicy policy{{40'000'000 * ATOMS_PER_UNIT, 50'000'000 * ATOMS_PER_UNIT,
            10'000'000 * ATOMS_PER_UNIT}, recipient};
        const IssuanceRecord genesis{uint256{1}, uint256{}, 0, {}};
        auto a = Work(genesis.block, 1, 99, 1, recipient);
        auto b = Work(genesis.block, 2, 198, 2, recipient);
        const auto ra = AccountWorkBlock(policy, genesis, a, 1, {});
        const auto rb = AccountWorkBlock(policy, genesis, b, 1, {});
        Require(ra && rb && ra->record.issued.mining == 99 && rb->record.issued.mining == 198 &&
            ra->eligible == std::vector<CAmount>{99,0}, "authenticated-recipient reward accounting");
        Require(!AccountWorkBlock(policy, genesis, Work(genesis.block, 3, 100, 0, recipient), 1, {}),
            "reject missing developer output");
        Require(!AccountWorkBlock(policy, genesis, Work(genesis.block, 4, 99, 1, CScript() << OP_3), 1, {}),
            "reject wrong developer recipient");
        Require(!AccountWorkBlock(policy, genesis, b, 2, {}), "reject height mismatch");
        Require(!AccountWorkBlock(policy, genesis, Work(uint256{2}, 5, 99, 1, recipient), 1, {}),
            "reject wrong parent");
        // Synthetic parent at height 512: one validated ordinary fee-paying
        // transfer, used solely to qualify the reward/eligible fee adapter.
        const IssuanceRecord mature_parent{uint256{7}, uint256{6}, 512, {700,0,7,0,0}};
        Coin mature{CTxOut{1000, CScript() << OP_TRUE}, 1, false};
        mature.stake_eligible = 700;
        CMutableTransaction payment;
        payment.vin.resize(1);
        payment.vin[0].prevout = COutPoint{Txid::FromUint256(uint256{8}),0};
        payment.vout.emplace_back(600, CScript() << OP_TRUE);
        auto fees_block = Work(mature_parent.block, 6, 497, 3, recipient);
        fees_block.vtx.push_back(MakeTransactionRef(std::move(payment)));
        fees_block.hashMerkleRoot = BlockMerkleRoot(fees_block);
        CBlockUndo fees_undo;
        fees_undo.vtxundo.emplace_back();
        fees_undo.vtxundo[0].vprevout.push_back(mature);
        const auto fee_result = AccountWorkBlock(policy, mature_parent, fees_block, 513, fees_undo);
        Require(fee_result && fee_result->fees == 400 &&
            fee_result->record.issued.mining == 799 &&
            fee_result->record.issued.development == 8 &&
            fee_result->eligible == std::vector<CAmount>{197,0}, "eligible fees conserved and developer ineligible");
        Require(!AccountWorkBlock(policy, mature_parent, fees_block, 513, {}), "reject incomplete undo");

        const COutPoint oa{a.vtx[0]->GetHash(), 0};
        const COutPoint ob{b.vtx[0]->GetHash(), 0};
        {
            CCoinsViewDB db(dbparams, {});
            CCoinsViewCache parent(&db);
            Require(parent.StageIssuance(genesis), "stage genesis");
            parent.SetBestBlock(genesis.block);
            {
                CCoinsViewCache child(&parent);
                Require(child.StageIssuance(ra->record), "stage child");
                AddCoins(child, *a.vtx[0], 1, false, ra->eligible);
                child.SetBestBlock(ra->record.block);
                child.Flush();
            }
            Require(parent.GetIssuanceAt(ra->record.block) == ra->record, "nested cache propagation");
            parent.Flush();
        }
        {
            CCoinsViewDB db(dbparams, {});
            Require(db.GetBestBlock() == ra->record.block &&
                db.GetIssuanceAt(db.GetBestBlock()) == ra->record, "reopen active ledger");
            const auto coin = db.GetCoin(oa);
            Require(coin && coin->stake_eligible == 99, "reopen reward provenance");
            CCoinsViewCache cache(&db);
            auto conflict = ra->record;
            ++conflict.issued.mining;
            Require(!cache.StageIssuance(conflict), "reject conflicting immutable record");
            auto orphan = rb->record;
            orphan.parent = uint256{123};
            Require(!cache.StageIssuance(orphan), "reject missing parent");
            Require(cache.SpendCoin(oa), "remove old branch output");
            Require(cache.StageIssuance(rb->record), "stage alternate branch");
            AddCoins(cache, *b.vtx[0], 1, false, rb->eligible);
            cache.SetBestBlock(rb->record.block);
            cache.Flush();
        }
        {
            CCoinsViewDB db(dbparams, {});
            Require(db.GetBestBlock() == rb->record.block &&
                db.GetIssuanceAt(db.GetBestBlock()) == rb->record &&
                db.GetIssuanceAt(ra->record.block) == ra->record, "reopen alternative branch");
            Require(!db.GetCoin(oa) && db.GetCoin(ob)->stake_eligible == 198, "branch coin boundary");
            CCoinsViewCache cache(&db);
            Require(cache.SpendCoin(ob), "rollback reward");
            cache.SetBestBlock(genesis.block);
            cache.Flush();
            Require(db.GetBestBlock() == genesis.block && db.GetIssuanceAt(genesis.block) == genesis,
                "rollback active issuance without recycling counter");
        }
        // Emulate the head marker left by an interrupted flush, not a real
        // power failure. Existing validated records are selectable by hash.
        {
            CDBWrapper raw(dbparams);
            CDBBatch batch(raw);
            batch.Erase(uint8_t{'B'});
            batch.Write(uint8_t{'H'}, std::vector<uint256>{ra->record.block, genesis.block});
            raw.WriteBatch(batch);
        }
        {
            CCoinsViewDB db(dbparams, {});
            Require(db.GetBestBlock().IsNull() &&
                db.GetHeadBlocks() == std::vector<uint256>{ra->record.block,genesis.block}, "head marker");
            Require(db.GetIssuanceAt(ra->record.block) == ra->record, "recover target ledger by hash");
            CCoinsViewCache replay(&db);
            AddCoins(replay, *a.vtx[0], 1, true, ra->eligible);
            replay.SetBestBlock(ra->record.block);
            replay.Flush();
            Require(db.GetBestBlock() == ra->record.block && db.GetHeadBlocks().empty() &&
                db.GetIssuanceAt(db.GetBestBlock()) == ra->record, "complete recovered tip");
        }
        std::cout << "PASS: native work reward accounting, eligible fee conservation, branch issuance records, LevelDB reopen and head-marker recovery\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}

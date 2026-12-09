// SPDX-License-Identifier: MIT
// Native constructor parity test against the independently solved regtest vector.
#include <kernel/founding_genesis_proof.h>
#include <consensus/merkle.h>
#include <script/script.h>
#include <iostream>
#include <charconv>
#include <atomic>
#include <chrono>
#include <span>
#include <thread>
#include <limits>
#include <string_view>
#include <stdexcept>
#include <vector>

namespace {
uint32_t ParseU32(std::string_view value, int radix)
{
    uint32_t out{};
    if (radix==16 && value.starts_with("0x")) value.remove_prefix(2);
    const auto result=std::from_chars(value.data(),value.data()+value.size(),out,radix);
    if (value.empty() || result.ec!=std::errc{} || result.ptr!=value.data()+value.size())
        throw std::runtime_error("Invalid unsigned 32-bit genesis input");
    return out;
}

// Bounded offline solving only. No selected mainnet values, wallet keys,
// node startup, factory mutation or file writes. Caller supplies an
// independently derived seed, explicitly selected timestamp/target and
// separately selected production work limit. No network is enabled.
// Measure the actual accelerated full-memory adapter on one host without
// starting a chain or accepting blocks. Dataset setup is reported separately.
int Benchmark(int argc, char** argv)
{
    using namespace xnuva::founding;
    using Clock=std::chrono::steady_clock;
    if (argc!=4) throw std::runtime_error("Usage: --benchmark <workers:1-16> <seconds:5-60>");
    const auto workers=ParseU32(argv[2],10);
    const auto seconds=ParseU32(argv[3],10);
    if (workers==0 || workers>16 || seconds<5 || seconds>60)
        throw std::runtime_error("Invalid benchmark bounds");
    const uint256 seed{mainnet_candidate::SEED};
    const auto bytes=std::span<const unsigned char>{seed.data(),seed.size()};
    const auto setup_begin=Clock::now();
    std::stop_source preparation;
    xnuva::pow::RandomXFullHasher full{std::as_bytes(bytes),workers,preparation.get_token()};
    const auto setup_end=Clock::now();
    auto header=ConstructGenesis(regtest::TIME+1,0x2000ffff,0);
    // Check one full-memory digest against the native reference; exclude
    // this warm-up and dataset construction from raw throughput.
    if (full.HashHeaderForWorker(0,header)!=xnuva::pow::RandomXHeaderHashV2(header,seed))
        throw std::runtime_error("Accelerated/reference digest mismatch");
    std::vector<uint64_t> counts(workers,0);
    std::atomic<bool> failed{false};
    const auto start=Clock::now();
    const auto deadline=start+std::chrono::seconds{seconds};
    {
        std::vector<std::jthread> threads;
        threads.reserve(workers);
        for (uint32_t i=0;i<workers;++i) {
            threads.emplace_back([&,i] {
                try {
                    auto candidate=header;
                    uint64_t nonce=i;
                    while (Clock::now()<deadline && !failed.load() &&
                           nonce<=std::numeric_limits<uint32_t>::max()) {
                        candidate.nNonce=static_cast<uint32_t>(nonce);
                        (void)full.HashHeaderForWorker(i,candidate);
                        ++counts[i];
                        nonce+=workers;
                    }
                } catch (...) { failed.store(true); }
            });
        }
    }
    const double elapsed=std::chrono::duration<double>(Clock::now()-start).count();
    uint64_t total=0;
    for (auto count:counts) {
        if (count==0) throw std::runtime_error("Benchmark worker made no progress");
        total+=count;
    }
    if (failed.load() || elapsed<=0 || total==0)
        throw std::runtime_error("Benchmark failed");
    std::cout<<"OFFLINE ACCELERATED RANDOMX RATE — NOT NETWORK QUALIFICATION\n"
             <<"workers="<<workers<<"\n"
             <<"dataset_setup_seconds="<<std::chrono::duration<double>(setup_end-setup_begin).count()<<"\n"
             <<"hashes="<<total<<"\n"
             <<"elapsed_seconds="<<elapsed<<"\n"
             <<"hashes_per_second="<<static_cast<double>(total)/elapsed<<"\n";
    return 0;
}

int Candidate(int argc, char** argv)
{
    using namespace xnuva::founding;
    if (argc!=8 || std::string_view(argv[1])!="--candidate")
        throw std::runtime_error("Usage: --candidate <unix-time> <compact-bits-hex> <seed-hex> <first-nonce> <attempts> <production-pow-limit-bits-hex>");
    const uint32_t time=ParseU32(argv[2],10);
    const uint32_t bits=ParseU32(argv[3],16);
    // Only the canonical pinned production seed is accepted. No runtime
    // hex decoding or general utility-library dependency is needed.
    const uint256 seed{mainnet_candidate::SEED};
    const uint32_t start=ParseU32(argv[5],10);
    const uint32_t attempts=ParseU32(argv[6],10);
    const uint32_t limit_bits=ParseU32(argv[7],16);
    bool negative=false,overflow=false,limit_negative=false,limit_overflow=false;
    arith_uint256 target,work_limit;
    target.SetCompact(bits,&negative,&overflow);
    work_limit.SetCompact(limit_bits,&limit_negative,&limit_overflow);
    if (time<=regtest::TIME || std::string_view(argv[4])!=mainnet_candidate::SEED ||
        negative || overflow || target==arith_uint256{} || target.GetCompact()!=bits ||
        limit_negative || limit_overflow || work_limit==arith_uint256{} ||
        work_limit.GetCompact()!=limit_bits || target>work_limit ||
        attempts==0 || uint64_t{start}+attempts>uint64_t{std::numeric_limits<uint32_t>::max()}+1)
        throw std::runtime_error("Invalid or fixture-derived genesis candidate parameters");
    auto block=ConstructGenesis(time,bits,start);
    for (uint64_t i=0;i<attempts;++i) {
        block.nNonce=static_cast<uint32_t>(uint64_t{start}+i);
        const auto proof=xnuva::pow::RandomXHeaderHashV2(block,seed);
        if (proof.IsNull() || UintToArith256(proof)>target) continue;
        Consensus::Params params{};
        params.hashGenesisBlock=block.GetHash();
        params.powLimit=ArithToUint256(work_limit);
        // Enable only the adaptive verifier branch on this disposable
        // parameter value; do not construct or enable a network.
        params.founding_adaptive.emplace();
        params.founding_genesis=Consensus::Params::FoundingGenesisVector{
            seed,block.hashMerkleRoot,proof};
        const auto verified=VerifyFoundingGenesisProof(block,params);
        if (!verified || *verified!=proof)
            throw std::runtime_error("Candidate failed independent native verification");
        std::cout<<"CANDIDATE ONLY — NOT MAINNET ACTIVATION\n"
                 <<"time="<<time<<"\n"
                 <<"bits="<<std::hex<<bits<<std::dec<<"\n"
                 <<"pow_limit_bits="<<std::hex<<limit_bits<<std::dec<<"\n"
                 <<"nonce="<<block.nNonce<<"\n"
                 <<"seed="<<seed.GetHex()<<"\n"
                 <<"merkle="<<block.hashMerkleRoot.GetHex()<<"\n"
                 <<"block_id="<<block.GetHash().GetHex()<<"\n"
                 <<"randomx_proof="<<proof.GetHex()<<"\n";
        return 0;
    }
    std::cerr<<"No candidate within supplied nonce range\n";
    return 2;
}
} // namespace

int main(int argc,char** argv)
{
    using namespace xnuva::founding;
    try {
        if (argc>1 && std::string_view(argv[1])=="--benchmark") return Benchmark(argc,argv);
        if (argc!=1) return Candidate(argc,argv);
        const auto block = ConstructGenesis(regtest::TIME, regtest::BITS, regtest::NONCE);
        if (block.vtx.size() != 1 || !block.vtx[0]->IsCoinBase() ||
            block.vtx[0]->vin.size() != 1 || block.vtx[0]->vout.size() != 1 ||
            block.vtx[0]->vout[0].nValue != 0 ||
            block.vtx[0]->vout[0].scriptPubKey != (CScript() << OP_RETURN) ||
            block.vtx[0]->vin[0].scriptSig != (CScript() << std::vector<unsigned char>(GENESIS_MESSAGE.begin(), GENESIS_MESSAGE.end())) ||
            BlockMerkleRoot(block) != block.hashMerkleRoot ||
            !VerifyRegtestGenesisProof(block)) {
            throw std::runtime_error("Native genesis mismatch");
        }
        // The native verifier must reject altered identity/target fields.
        CBlockHeader changed = block;
        ++changed.nNonce;
        if (VerifyRegtestGenesisProof(changed)) throw std::runtime_error("Changed nonce accepted");
        changed = block; ++changed.nTime;
        if (VerifyRegtestGenesisProof(changed)) throw std::runtime_error("Changed time accepted");
        changed = block; changed.nBits = 0x2100ffff;
        if (VerifyRegtestGenesisProof(changed)) throw std::runtime_error("Changed target accepted");
        changed = block; changed.hashMerkleRoot.SetNull();
        if (VerifyRegtestGenesisProof(changed)) throw std::runtime_error("Changed merkle accepted");
        changed = block; changed.hashPrevBlock = uint256{regtest::BLOCK_ID};
        if (VerifyRegtestGenesisProof(changed)) throw std::runtime_error("Changed predecessor accepted");
        std::cout << "PASS: native regtest genesis identity, RandomX proof and mutation rejection\n"
                  << "block_id=" << block.GetHash().GetHex() << "\n"
                  << "randomx_proof=" << regtest::PROOF << "\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}

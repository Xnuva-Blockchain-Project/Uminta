# Historical maturity fixture reference

Preserved from core/src/test/util/setup_common.cpp at d38d8c2521a7df38cbcdef4203f7e7ce3002a541.
Original notice: Copyright (c) 2011-present The Bitcoin Core developers. MIT licence (COPYING).

Historical clock: 1763856000 + 60. The original donor identity assertion is preserved below for provenance, not a valid Uminta reference. A new deterministic native fixture pin must be qualified after consensus integration.

```cpp
        // Aurzola deterministic tip reproduced in FOUNDATION-005B.
        // Retain strict identity checks on every fixture construction.
        Assert(chain.Tip()->GetBlockHash().ToString() ==
               "75b043b13a87caf476575dcd80c210e9ebb24a3ab3d621c0e9675397e0b5d1be");
        std::cerr << "AURZOLA_FIXTURE_TIP="
                  << chain.Tip()->GetBlockHash().ToString()
                  << std::endl;
```

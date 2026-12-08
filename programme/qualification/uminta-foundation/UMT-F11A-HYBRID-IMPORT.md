# UMT-F11A — historical hybrid import correction

Evidence: F10D regtest height 1439; crash restart at 1279; independent reindex of preserved block files loaded only 513 records including genesis, stopping at height 512. Expected original tip: 073db16aef5a8b9ad1497b9c304a9bb65558ee67ffff41615e86f1d940271666.

Correct the disk-position rejection in stake admission without removing authenticated-parent, proof, signature, branch bounds, or cancellation checks. Operational hybrid imports activate incrementally outside cs_main. Deferred disk records are decoded as untrusted data and passed through the same AcceptBlock admission. Import errors are logged. No production activation, monetary, or GUI policy changes.

Qualification pending: native compilation, fresh reindex of an independent copy of preserved blk/xor files with regenerated undo, exact original tip or documented branch divergence, direct/indexed coin statistics reconciliation, wallet reconciliation, restart, out-of-order/competing branch and mutated proof regression. Manual invalidation flags are not necessarily reproduced by raw block-file import. Crash durability is a separate open requirement; do not treat this patch as production qualification.

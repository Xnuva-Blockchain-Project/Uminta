# UMT-REL-08C — corrective engineering, 11 December 2026

Campaign 2 (48776314195) failed on Windows (missing Makefile), Ubuntu (Cap'n Proto 0.8.0 rejected by the CVE gate), macOS (AppleClang 17 libc++ lacks std::stop_token).

- Restored depends/Makefile from the existing modern-core gitlink 9be056a8a72b624dae9623b2f7bded92c2a21c91. Its Git blob is fde108d2c2c99ffe36c961a4e95f43167fe0eb4b. Recursive Git tree comparison of all other upstream depends blobs and modes found no differences or omissions. Root ignore exception prevents accidental omission.
- Native Unix CI builds Cap'n Proto 1.5.0 from checksum-verified upstream archive and explicitly selects its CMake config. SHA-256 cross-checked against FreeBSD ports commit 606aeee564c6015f07812f3426929d090b77bd35. Existing upstream depends recipe remains 1.3.0, not silently changed.
- macOS qualification uses Homebrew LLVM 21 and its libc++/unwind, with an explicit C++20 cancellation compile/link/run probe. This is a toolchain approach, not a source-level change to staking. Mixed system/Homebrew runtime compatibility, linkage and clean-machine portability are not yet qualified.
- Windows retains existing monolithic configuration; no IPC security bypass on Unix.
- Manual workflow has preflight (default) and build phases, and individual platform selection. Source checkout is the immutable workflow dispatch commit SHA, recorded with submodule status. No deployment or release publication.
- Build artifacts record architecture, dynamic dependencies, configuration and checksums. Native Windows runtime, ML-DSA sign/verify, RandomX/Shield transaction acceptance, macOS bundle/runtime portability and all other release gates remain open. No CI run or native runtime test was performed for this corrective commit.
- Independent review before next full build; do not infer successful compilation from this change.


## Independent review follow-up

Dot verified the 82 dependency files and identified two configuration assertion defects. Windows now asserts the effective IPC OFF configuration summary rather than depending on a BOOL cache type. Unix CapnProto_DIR is explicitly typed PATH and the exact-path assertion remains; effective IPC ON is also checked. LLVM 21 approach accepted at source level; clean macOS runtime without Homebrew remains a separate qualification gate. No build or preflight has run for this follow-up.

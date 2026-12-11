# UMT-REL-08D — focused corrective review

Baseline 329779ec55059e94ed6e50cc9f0193acaa31361c; campaign 6: https://github.com/Xnuva-Blockchain-Project/Uminta/actions/runs/48785435246

Windows failed at founding_stake.cpp:16, missing boost/multiprecision/cpp_int.hpp. Pinned Boost 1.90.0 recipe selected multi_index, signals2 and test only. Add multiprecision to same checksum-pinned recipe; verify installed header and cross-compile a probe before OpenSSL/application compilation. No arithmetic changes.

macOS failed before Cap'n Proto configuration because Bash nounset rejects empty array expansion. Use the Bash-compatible conditional expansion at both sites. No C++ cancellation changes.

Remove separate preflight dispatch input and guards; retain integrated checks. Default platform windows-and-macos, with all and individual selections retained. Ubuntu full compilation passed at baseline: artifact https://github.com/Xnuva-Blockchain-Project/Uminta/actions/runs/48785435246/artifacts/16522619750 (7-day retention). Preserve exact provenance, do not claim it was built from this new commit. No automatic release or deployment. No new application code changes.

Review required before dispatch: verify dependency recipe closure and include path, Bash compatibility, matrix/guards, unchanged feature assertions, artifact provenance and macOS runtime/library portability. Static structural checks and exact readback are not full native builds. No guarantee of remaining platform compilation success.

# UMT-REL-10A — independent review corrections

Base: 4a3ab16dc80cf5f42ce628283eb94429e430aab1. Dot NO-GO: Python 3.10 lacks hashlib.file_digest; genesis assertion and failure evidence incomplete.

Pin actions/setup-python at verified v6 commit with Python 3.12 and native architecture. Use python consistently including xvfb-run. Assert exact mainnet genesis 2747cbcdc7fe738c13bb2aa2c317a2bc947710dc338a12fbdb5608b6ed5ee6e4, blocks=0, headers=0 for daemon and GUI; identical identity confirmed in core/src/kernel/mainnet_identity_candidate.h at both original build refs. Append RPC attempt and timeout output. Run final integrity in finally; independently attempt macOS signature even if hashing fails. Record explicit failure and traceback; workflow fallback covers prerequisite failures. Preserve existing graceful stop and terminate/kill fallback.

No artifact IDs, digests, application binaries, runtime dependencies, packaging or compilation workflow changed. Native execution not yet tested. Application-level P2P isolation only, not host egress verification. Hosted smoke qualification is not clean-machine acceptance or production readiness. Request Dot GO for one campaign only.

# Uminta Core — development build

The active native source is `core/`. Follow the [repository installation instructions](../INSTALL) for the current build configuration and isolated qualification targets.

Use a fresh build directory after a source-path change. CMake caches absolute paths. The inherited [platform dependency references](doc/) are technical guidance, not approved Uminta deployment instructions.

Native CPU mining, RandomX, Quantum Shield modules, wallet and GUI are required for the production candidate. Their build selection does not establish consensus activation or runtime qualification.

**Do not install or launch against live networks or existing wallet data.** Network startup remains held until independent native consensus is qualified. No production installer or binary is approved.

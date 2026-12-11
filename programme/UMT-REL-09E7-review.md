# UMT-REL-09E7 — Qt configuration bundle layout

Campaign #6: https://github.com/Xnuva-Blockchain-Project/Uminta/actions/runs/48832518285/job/150150441961

Dependency restoration passed all 23 version checks; relocation and nested signing reached final app signing, which failed explicitly on Contents/MacOS/qt.conf.

Remove the duplicate configuration from MacOS, retaining Contents/Resources/qt.conf with Prefix = . and Plugins = PlugIns. Qt documents that the macOS prefix is relative to Contents and discovers configuration in Resources. Apple requires non-code resources outside nested-code locations. Add a fail-closed check that MacOS contains exactly the registered executable paths before signing.

References:
- https://doc.qt.io/qt-6/qt-conf.html
- https://developer.apple.com/library/archive/technotes/tn2206/

No changes to workflow, dependency pins, original binaries, signing order, strict verification, relocation or runtime gates. Native execution remains pending. Request independent GO for one packaging campaign only.

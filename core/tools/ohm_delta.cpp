// ohm_delta: makes and checks the delta update files CI publishes with each release.
//   ohm_delta make <old app> <new app> <out.ohmdelta> <from version> <to version> <platform>
//   ohm_delta apply <old app> <file.ohmdelta> <staged new app>
//   ohm_delta tree <app>      (lists files with their SHA-256)
// An app is the .app bundle, the install folder or the AppImage file.

#include "ohm/Delta.h"

#include <cstdio>
#include <string>

int main(int argc, char** argv)
{
    const std::string cmd = argc > 1 ? argv[1] : "";
    std::string error;
    if (cmd == "make" && argc == 8) {
        ohm::DeltaStats s;
        if (!ohm::makeTreeDelta(argv[2], argv[3], argv[5], argv[6], argv[7], argv[4], &s, error)) {
            std::fprintf(stderr, "ohm_delta: %s\n", error.c_str());
            return 1;
        }
        std::printf("%s: %zu same, %zu patched, %zu new, %zu removed, %.1f MB\n", argv[4], s.copied, s.patched, s.added, s.removed,
                    static_cast<double>(s.bytes) / 1e6);
        return 0;
    }
    if (cmd == "apply" && argc == 5) {
        if (!ohm::applyTreeDelta(argv[2], argv[3], argv[4], error)) {
            std::fprintf(stderr, "ohm_delta: %s\n", error.c_str());
            return 1;
        }
        std::printf("built %s\n", argv[4]);
        return 0;
    }
    if (cmd == "tree" && argc == 3) {
        std::vector<ohm::TreeEntry> tree;
        if (!ohm::scanTree(argv[2], tree, error)) {
            std::fprintf(stderr, "ohm_delta: %s\n", error.c_str());
            return 1;
        }
        for (const auto& e : tree)
            std::printf("%s  %s%s\n", e.kind == ohm::TreeEntry::Kind::File ? e.sha.c_str() : (e.kind == ohm::TreeEntry::Kind::Dir ? "dir" : "link"),
                        e.path.c_str(), e.exec ? "  (x)" : "");
        return 0;
    }
    std::fprintf(stderr, "usage:\n  ohm_delta make <old app> <new app> <out.ohmdelta> <from> <to> <platform>\n"
                         "  ohm_delta apply <old app> <file.ohmdelta> <staged app>\n  ohm_delta tree <app>\n");
    return 2;
}

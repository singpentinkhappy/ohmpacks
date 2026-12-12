#pragma once
// Delta updates: a release ships, next to each full installer, a small file
// that turns the previous version's installed app into the new one
// ("OHMPACKS-<platform>-update-from-<version>.ohmdelta"). Unchanged files are
// copied, changed ones patched (a byte-level diff that finds moved blocks),
// new ones stored whole. Every result is checked against the SHA-256 the delta
// lists, and the delta itself against GitHub's digest, so a modified install
// or a bad download falls back to the full installer.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ohm {

// SHA-256 as 64 lowercase hex characters.
std::string sha256Hex(const void* data, size_t size);
std::string sha256File(const std::string& path); // "" when unreadable

// Byte deltas.
std::vector<uint8_t> makeByteDelta(const std::vector<uint8_t>& oldData, const std::vector<uint8_t>& newData);
bool applyByteDelta(const std::vector<uint8_t>& oldData, const std::vector<uint8_t>& delta, std::vector<uint8_t>& out);

// An installed app as a tree: the .app bundle, the install folder, or one file
// (an AppImage). Paths use '/', relative to the root ("" for a single file).
struct TreeEntry {
    enum class Kind { File, Link, Dir } kind = Kind::File;
    std::string path, sha, link;
    uint64_t size = 0;
    bool exec = false;
};
// Leaves out what an install adds by itself (the Windows uninstaller and its log, .DS_Store).
bool scanTree(const std::string& root, std::vector<TreeEntry>& out, std::string& error);

struct DeltaStats { size_t copied = 0, patched = 0, added = 0, removed = 0; uint64_t bytes = 0; };

// Writes the delta from the tree at oldRoot to the tree at newRoot.
bool makeTreeDelta(const std::string& oldRoot, const std::string& newRoot, const std::string& fromVersion,
                   const std::string& toVersion, const std::string& platform, const std::string& outFile,
                   DeltaStats* stats, std::string& error);

struct DeltaInfo { std::string from, to, platform; std::vector<std::string> removed; };
bool readDeltaInfo(const std::string& deltaFile, DeltaInfo& out, std::string& error);

// Builds the new version at stagedRoot (which must not exist yet) from the
// installed oldRoot and the delta. progress (0..1) may return false to stop.
bool applyTreeDelta(const std::string& oldRoot, const std::string& deltaFile, const std::string& stagedRoot,
                    std::string& error, const std::function<bool(double)>& progress = {});

// "OHMPACKS-macos-update-from-0.7.0.ohmdelta"
std::string deltaAssetName(const std::string& platform, const std::string& fromVersion);

} // namespace ohm

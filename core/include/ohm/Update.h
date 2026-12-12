#pragma once
// Update check: reads GitHub's "latest release" answer and decides whether it is
// newer than the running app and which download fits this platform.

#include <string>

namespace ohm {

// Compares dotted versions ("v0.8.0", "0.7.12", "1.0"); missing parts count as 0.
// Returns <0 when a is older than b, 0 when equal, >0 when a is newer.
int compareVersions(const std::string& a, const std::string& b);

struct ReleaseInfo {
    std::string version;     // "0.8.0" (tag without the leading v)
    std::string pageUrl;     // the release page on GitHub
    std::string downloadUrl; // the installer for this platform, or empty
    std::string sha256;      // its SHA-256 (lowercase hex) from GitHub's asset digest, or empty
    long long size = 0;      // its size in bytes, 0 when unknown
    std::string notes;       // release notes (Markdown), shortened
    // The small update from the running version, when the release has one (Delta.h).
    std::string deltaUrl, deltaSha256;
    long long deltaSize = 0;
};

// platform: "windows", "macos", "linux", "android" or "ios".
// Returns false when the text is not a published (non-draft, non-prerelease) release.
// currentVersion (optional) finds the delta update from that version.
bool parseLatestRelease(const std::string& json, const std::string& platform, ReleaseInfo& out,
                        const std::string& currentVersion = {});

// True for a 64-character lowercase hex SHA-256.
bool isSha256(const std::string& hex);

// The release asset name each platform downloads, as CI publishes them.
const char* installerAssetName(const std::string& platform);

} // namespace ohm

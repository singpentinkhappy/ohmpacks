#include "ohm/Update.h"

#include "ohm/Delta.h"
#include "ohm/Json.h"

#include <cctype>
#include <vector>

namespace ohm {

namespace {

std::vector<long> versionParts(const std::string& v)
{
    std::vector<long> parts;
    size_t i = 0;
    while (i < v.size() && !std::isdigit(static_cast<unsigned char>(v[i]))) ++i; // "v", "OHMPACKS "
    long current = 0;
    bool any = false;
    for (; i < v.size(); ++i) {
        const char c = v[i];
        if (std::isdigit(static_cast<unsigned char>(c))) { current = current * 10 + (c - '0'); any = true; }
        else if (c == '.') { parts.push_back(current); current = 0; any = false; }
        else break; // "-beta", "+build"
    }
    if (any || !parts.empty()) parts.push_back(current);
    return parts;
}

} // namespace

int compareVersions(const std::string& a, const std::string& b)
{
    const auto pa = versionParts(a), pb = versionParts(b);
    const size_t n = pa.size() > pb.size() ? pa.size() : pb.size();
    for (size_t i = 0; i < n; ++i) {
        const long x = i < pa.size() ? pa[i] : 0, y = i < pb.size() ? pb[i] : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

bool isSha256(const std::string& hex)
{
    if (hex.size() != 64) return false;
    for (char c : hex)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

const char* installerAssetName(const std::string& platform)
{
    if (platform == "windows") return "OHMPACKS-windows-setup.exe";
    if (platform == "macos")   return "OHMPACKS-macos.dmg";
    if (platform == "linux")   return "OHMPACKS-linux-x86_64.AppImage";
    if (platform == "android") return "OHMPACKS-android.apk";
    if (platform == "ios")     return "OHMPACKS-ios-unsigned.ipa";
    return "";
}

bool parseLatestRelease(const std::string& json, const std::string& platform, ReleaseInfo& out, const std::string& currentVersion)
{
    Json j;
    if (!Json::parse(json, j) || !j.isObject()) return false;
    if (j["draft"].boolean() || j["prerelease"].boolean()) return false;
    const std::string tag = j["tag_name"].string();
    if (versionParts(tag).empty()) return false;
    out = {};
    out.version = tag.substr(tag.find_first_of("0123456789"));
    out.pageUrl = j["html_url"].string();
    out.notes = j["body"].string();
    if (out.notes.size() > 1200) out.notes = out.notes.substr(0, 1200) + "...";
    const std::string wanted = installerAssetName(platform);
    for (const auto& asset : j["assets"].items())
        if (!wanted.empty() && asset["name"].string() == wanted) {
            out.downloadUrl = asset["browser_download_url"].string();
            out.size = static_cast<long long>(asset["size"].number(0));
            // GitHub gives every release asset a digest: "sha256:<hex>".
            const std::string digest = asset["digest"].string();
            if (digest.rfind("sha256:", 0) == 0 && isSha256(digest.substr(7))) out.sha256 = digest.substr(7);
        }
    const std::string delta = currentVersion.empty() ? std::string() : deltaAssetName(platform, currentVersion);
    for (const auto& asset : j["assets"].items())
        if (!delta.empty() && asset["name"].string() == delta) {
            const std::string digest = asset["digest"].string();
            if (digest.rfind("sha256:", 0) != 0 || !isSha256(digest.substr(7))) continue; // never without a checksum
            out.deltaUrl = asset["browser_download_url"].string();
            out.deltaSize = static_cast<long long>(asset["size"].number(0));
            out.deltaSha256 = digest.substr(7);
        }
    return true;
}

} // namespace ohm

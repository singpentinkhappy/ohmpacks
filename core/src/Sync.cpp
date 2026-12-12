#include "ohm/Sync.h"

#include "ohm/Json.h"

#include <algorithm>
#include <cctype>

namespace ohm {
namespace {
std::string lower(std::string s)
{
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool allDigits(const std::string& s)
{
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}
std::string trim(std::string s)
{
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    return s;
}
} // namespace

const char* syncServiceName(SyncService s) noexcept
{
    switch (s) {
        case SyncService::ICloud: return "iCloud Drive";
        case SyncService::GoogleDrive: return "Google Drive";
        case SyncService::Dropbox: return "Dropbox";
        case SyncService::OneDrive: return "OneDrive";
        case SyncService::Other: break;
    }
    return "Synced folder";
}

SyncService guessSyncService(const std::string& path)
{
    const std::string p = lower(path);
    if (p.find("mobile documents") != std::string::npos || p.find("clouddocs") != std::string::npos || p.find("icloud") != std::string::npos)
        return SyncService::ICloud;
    if (p.find("googledrive") != std::string::npos || p.find("google drive") != std::string::npos || p.find("my drive") != std::string::npos)
        return SyncService::GoogleDrive;
    if (p.find("dropbox") != std::string::npos) return SyncService::Dropbox;
    if (p.find("onedrive") != std::string::npos) return SyncService::OneDrive;
    return SyncService::Other;
}

std::string conflictOriginal(const std::string& fileName, const std::function<bool(const std::string&)>& exists)
{
    const auto dot = fileName.rfind('.');
    if (dot == std::string::npos || dot == 0) return {};
    const std::string stem = fileName.substr(0, dot), ext = fileName.substr(dot);
    auto candidate = [&](const std::string& base) -> std::string {
        const std::string b = trim(base);
        if (b.empty() || b == stem) return {};
        const std::string name = b + ext;
        return !exists || exists(name) ? name : std::string();
    };
    // "Song (1)", "Song (conflicted copy ...)", "Song (Mira's MacBook)", "Song (from Studio PC)".
    if (!stem.empty() && stem.back() == ')') {
        const auto open = stem.rfind('(');
        if (open != std::string::npos && open > 0) {
            const std::string inside = lower(stem.substr(open + 1, stem.size() - open - 2));
            const std::string base = stem.substr(0, open);
            if (allDigits(inside) || inside.find("conflict") != std::string::npos || inside.rfind("from ", 0) == 0) return candidate(base);
            if (auto c = candidate(base); !c.empty()) return c; // a device name, when the original is there
        }
    }
    // "Song 2" (iCloud) and "Song-LAPTOP-7Q2" (OneDrive adds the computer's name): only next to the original.
    const auto space = stem.rfind(' ');
    if (space != std::string::npos && allDigits(stem.substr(space + 1))) {
        if (auto c = candidate(stem.substr(0, space)); !c.empty()) return c;
    }
    for (auto dash = stem.find('-'); dash != std::string::npos; dash = stem.find('-', dash + 1)) {
        const std::string rest = stem.substr(dash + 1);
        if (rest.empty() || !std::all_of(rest.begin(), rest.end(), [](char c) { return std::isupper(static_cast<unsigned char>(c)) || std::isdigit(static_cast<unsigned char>(c)) || c == '-'; }))
            continue;
        if (exists && exists(stem.substr(0, dash) + ext)) return stem.substr(0, dash) + ext;
    }
    return {};
}

std::string conflictCopyName(const std::string& fileName, const std::string& device)
{
    const auto dot = fileName.rfind('.');
    const std::string stem = dot == std::string::npos ? fileName : fileName.substr(0, dot);
    const std::string ext = dot == std::string::npos ? std::string() : fileName.substr(dot);
    std::string who;
    for (char c : device) who += (c == '/' || c == '\\' || c == ':' || c == '(' || c == ')') ? ' ' : c;
    who = trim(who);
    return stem + " (from " + (who.empty() ? std::string("another device") : who) + ")" + ext;
}

std::string SyncLock::toJson() const
{
    Json j = Json::object();
    j.set("device", device);
    j.set("updated", static_cast<double>(updatedMs));
    return j.dump();
}

bool SyncLock::fromJson(const std::string& text, SyncLock& out)
{
    Json j;
    if (!Json::parse(text, j) || !j.isObject() || !j["device"].isString()) return false;
    out.device = j["device"].string();
    out.updatedMs = static_cast<int64_t>(j["updated"].number(0));
    return true;
}

bool SyncLock::heldElsewhere(const std::string& thisDevice, int64_t nowMs) const noexcept
{
    return !device.empty() && device != thisDevice && nowMs - updatedMs < kSyncLockStaleMs && updatedMs - nowMs < kSyncLockStaleMs;
}

} // namespace ohm

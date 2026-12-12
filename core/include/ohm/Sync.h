#pragma once
// Cloud sync through a folder the operating system already keeps in sync
// (iCloud Drive, Google Drive, Dropbox, OneDrive). OHMPACKS saves songs there
// like any file; these helpers recognise the services, the conflict copies
// they make when two devices change the same file, and the small lock file
// that says a song is open on another device.

#include <cstdint>
#include <functional>
#include <string>

namespace ohm {

enum class SyncService { ICloud, GoogleDrive, Dropbox, OneDrive, Other };

const char* syncServiceName(SyncService s) noexcept;
// Which service keeps a folder in sync, from its path.
SyncService guessSyncService(const std::string& path);

// When `fileName` is a conflict copy made by a sync service ("Song (1).ohm",
// "Song 2.ohm", "Song (conflicted copy 2026-12-10).ohm", "Song (Mira's MacBook).ohm",
// "Song-LAPTOP-7Q2.ohm"), the original's file name ("Song.ohm"); otherwise "".
// `exists` decides the unclear cases: a copy only counts when the original exists.
std::string conflictOriginal(const std::string& fileName, const std::function<bool(const std::string&)>& exists);

// The name for a copy OHMPACKS saves itself when the song changed on another
// device since it was opened: "Song (from Studio PC).ohm".
std::string conflictCopyName(const std::string& fileName, const std::string& device);

// "Song.ohm" -> "Song.ohm.lock": who has the song open.
struct SyncLock {
    std::string device;
    int64_t updatedMs = 0; // milliseconds since 1970, refreshed while the song is open
    std::string toJson() const;
    static bool fromJson(const std::string& text, SyncLock& out);
    // Open somewhere else right now (a lock left by a crash goes stale after 5 minutes).
    bool heldElsewhere(const std::string& thisDevice, int64_t nowMs) const noexcept;
};
inline constexpr int64_t kSyncLockStaleMs = 5 * 60 * 1000;
inline constexpr int64_t kSyncLockRefreshMs = 60 * 1000;

} // namespace ohm

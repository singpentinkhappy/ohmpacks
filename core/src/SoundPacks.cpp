#include "ohm/SoundPacks.h"

#include "ohm/Engine.h" // AudioData
#include "ohm/Json.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace ohm {

namespace {

double clampd(double v, double lo, double hi) { return std::isfinite(v) ? std::clamp(v, lo, hi) : lo; }

bool safeFile(const std::string& f)
{
    // Files stay inside the pack folder: no absolute paths, no "..".
    if (f.empty() || f.front() == '/' || f.front() == '\\' || f.find("..") != std::string::npos || f.find(':') != std::string::npos)
        return false;
    return true;
}

std::string joinPath(const std::string& dir, const std::string& file)
{
    if (dir.empty()) return file;
    const char last = dir.back();
    return (last == '/' || last == '\\') ? dir + file : dir + "/" + file;
}

} // namespace

bool parseSoundPack(std::string_view text, const std::string& dir, SoundPack& out, std::string* error)
{
    Json root;
    if (!Json::parse(text, root, error)) return false;
    auto fail = [&](const char* why) { if (error) *error = why; return false; };
    if (!root.isObject()) return fail("pack.json is not an object");
    if (root["format"].integer(0) != 1) return fail("unknown sound pack format");
    SoundPack p;
    p.id = root["id"].string("");
    p.name = root["name"].string(p.id);
    p.version = root["version"].integer(1);
    p.dir = dir;
    if (p.id.empty()) return fail("sound pack without an id");
    for (const auto& ij : root["instruments"].items()) {
        PackInstrument pi;
        pi.id = ij["id"].string("");
        if (pi.id.empty()) continue;
        pi.license = ij["license"].string("");
        pi.credit = ij["credit"].string("");
        pi.source = ij["source"].string("");
        pi.attack = static_cast<float>(clampd(ij["attack"].number(0.001), 0.0002, 2.0));
        pi.release = static_cast<float>(clampd(ij["release"].number(0.3), 0.005, 10.0));
        pi.velTrack = static_cast<float>(clampd(ij["velTrack"].number(0.7), 0.0, 1.0));
        pi.oneShot = ij["oneShot"].boolean(false);
        for (const auto& r : ij["rows"].items()) pi.rows.push_back(r.string(""));
        for (const auto& zj : ij["zones"].items()) {
            PackZone z;
            z.file = zj["file"].string("");
            if (!safeFile(z.file)) continue;
            z.root = clampd(zj["root"].number(60.0), -24.0, 160.0);
            z.lo = std::clamp(zj["lo"].integer(0), 0, 127);
            z.hi = std::clamp(zj["hi"].integer(127), z.lo, 127);
            z.loVel = std::clamp(zj["loVel"].integer(1), 1, 127);
            z.hiVel = std::clamp(zj["hiVel"].integer(127), z.loVel, 127);
            z.row = std::clamp(zj["row"].integer(-1), -1, 127);
            z.gain = static_cast<float>(clampd(zj["gain"].number(1.0), 0.0, 8.0));
            if (zj.has("loopStart") && zj.has("loopEnd")) {
                const double a = zj["loopStart"].number(-1), b = zj["loopEnd"].number(-1);
                if (std::isfinite(a) && std::isfinite(b) && a >= 0 && b > a + 16) {
                    z.loopStart = static_cast<int64_t>(a);
                    z.loopEnd = static_cast<int64_t>(b);
                }
            }
            pi.zones.push_back(std::move(z));
        }
        if (!pi.zones.empty()) p.instruments.push_back(std::move(pi));
    }
    for (const auto& ij : root["impulses"].items()) {
        PackImpulse im;
        im.id = ij["id"].string("");
        im.name = ij["name"].string(im.id);
        im.file = ij["file"].string("");
        im.license = ij["license"].string("");
        im.credit = ij["credit"].string("");
        im.source = ij["source"].string("");
        if (!im.id.empty() && safeFile(im.file)) p.impulses.push_back(std::move(im));
    }
    out = std::move(p);
    return true;
}

SoundLibrary& SoundLibrary::get()
{
    static SoundLibrary lib;
    return lib;
}

void SoundLibrary::setLoader(SampleLoader loader)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    loader_ = std::move(loader);
    failed_.clear();
}

void SoundLibrary::addPack(SoundPack pack)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    removePack(pack.id);
    packs_.push_back(std::move(pack));
    failed_.clear();
}

void SoundLibrary::removePack(std::string_view id)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = std::find_if(packs_.begin(), packs_.end(), [&](const SoundPack& p) { return p.id == id; });
    if (it == packs_.end()) return;
    for (const auto& pi : it->instruments) {
        auto l = loaded_.find(pi.id);
        if (l != loaded_.end()) { retired_.push_back(l->second); loaded_.erase(l); }
    }
    for (const auto& im : it->impulses) impulseCache_.erase(im.id);
    packs_.erase(it);
}

std::vector<SoundPack> SoundLibrary::packs() const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return packs_;
}

void SoundLibrary::setEnabled(bool on)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    enabled_ = on;
}

bool SoundLibrary::enabled() const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return enabled_;
}

bool SoundLibrary::findSource(std::string_view id, std::string& dir, PackInstrument& out) const
{
    // A later pack wins (a downloaded update over the bundled one).
    for (auto p = packs_.rbegin(); p != packs_.rend(); ++p)
        for (const auto& pi : p->instruments)
            if (pi.id == id) { dir = p->dir; out = pi; return true; }
    return false;
}

bool SoundLibrary::hasSamples(std::string_view id) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::string dir;
    PackInstrument pi;
    return findSource(id, dir, pi);
}

std::shared_ptr<const Instrument> SoundLibrary::build(const std::string& dir, const PackInstrument& pi,
                                                     const std::atomic<bool>* cancel, bool& cancelled)
{
    cancelled = false;
    const Instrument* base = synthesizedInstrument(pi.id);
    if (!base || !loader_) return nullptr;
    auto inst = std::make_shared<Instrument>(*base);
    inst->sampled = true;
    inst->attack = pi.attack;
    inst->release = pi.release;
    inst->velTrack = pi.velTrack;
    inst->oneShot = pi.oneShot || base->isDrum();
    inst->roundRobin = std::make_shared<std::atomic<uint32_t>>(0u);
    inst->zones.clear();
    if (inst->description.find("recorded") == std::string::npos) inst->description += " \xc2\xb7 recorded";
    if (base->isDrum() && !pi.rows.empty()) {
        // The pack's rows; rows the built-in kit also has keep its synthesis as a fallback.
        std::vector<PercSound> rows;
        for (size_t r = 0; r < pi.rows.size(); ++r) {
            PercSound ps = r < base->rows.size() ? base->rows[r] : PercSound{};
            ps.name = pi.rows[r].empty() ? ps.name : pi.rows[r];
            rows.push_back(std::move(ps));
        }
        for (size_t r = pi.rows.size(); r < base->rows.size(); ++r) rows.push_back(base->rows[r]);
        inst->rows = std::move(rows);
    }
    std::map<std::string, std::shared_ptr<const AudioData>> decoded; // a file used by several zones is read once
    for (const auto& z : pi.zones) {
        if (cancel && cancel->load()) { cancelled = true; return nullptr; }
        auto& d = decoded[z.file];
        if (!d) d = loader_(joinPath(dir, z.file));
        if (!d || d->frames() < 2) continue;
        SamplerZone sz;
        sz.data = d;
        sz.rootHz = 440.0 * std::pow(2.0, (z.root - 69.0) / 12.0);
        sz.loKey = static_cast<float>(z.lo) - 0.5f;
        sz.hiKey = static_cast<float>(z.hi) + 0.5f;
        sz.loVel = z.loVel; sz.hiVel = z.hiVel;
        sz.gain = z.gain;
        sz.row = z.row;
        const auto frames = static_cast<int64_t>(d->frames());
        if (z.loopEnd > z.loopStart && z.loopStart >= 0) {
            sz.loopEnd = std::min<int64_t>(z.loopEnd, frames);
            sz.loopStart = std::min<int64_t>(z.loopStart, sz.loopEnd - 16);
            if (sz.loopStart < 0) sz.loopStart = sz.loopEnd = -1;
        }
        inst->zones.push_back(std::move(sz));
    }
    if (inst->zones.empty()) return nullptr;
    return inst;
}

const Instrument* SoundLibrary::instrument(std::string_view id)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return load(id, !deferred_);
}

void SoundLibrary::setDeferredLoading(std::function<void(const std::string&)> request)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    deferred_ = std::move(request);
}

bool SoundLibrary::isLoaded(std::string_view id) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return loaded_.find(id) != loaded_.end();
}

const Instrument* SoundLibrary::load(std::string_view id, bool allowDecode, const std::atomic<bool>* cancel)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!enabled_) return nullptr;
    if (auto it = loaded_.find(id); it != loaded_.end()) return it->second.get();
    if (failed_.count(std::string(id))) return nullptr;
    std::string dir;
    PackInstrument pi;
    if (!findSource(id, dir, pi)) return nullptr;
    if (!allowDecode) {
        if (deferred_) deferred_(std::string(id));
        return nullptr;
    }
    bool cancelled = false;
    auto inst = build(dir, pi, cancel, cancelled);
    if (cancelled) return nullptr;
    if (!inst) { failed_[std::string(id)] = true; return nullptr; }
    const Instrument* raw = inst.get();
    loaded_[std::string(id)] = std::move(inst);
    return raw;
}

void SoundLibrary::preload(const std::vector<std::string>& ids, const std::atomic<bool>* cancel)
{
    for (const auto& id : ids) {
        if (cancel && cancel->load()) return;
        load(id, true, cancel);
    }
}

std::vector<PackImpulse> SoundLibrary::impulses() const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::vector<PackImpulse> out;
    for (const auto& p : packs_)
        for (const auto& im : p.impulses)
            if (std::none_of(out.begin(), out.end(), [&](const PackImpulse& o) { return o.id == im.id; })) out.push_back(im);
    return out;
}

std::shared_ptr<const AudioData> SoundLibrary::impulse(std::string_view id)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (auto it = impulseCache_.find(id); it != impulseCache_.end()) return it->second;
    if (!loader_) return nullptr;
    for (auto p = packs_.rbegin(); p != packs_.rend(); ++p)
        for (const auto& im : p->impulses)
            if (im.id == id) {
                auto d = loader_(joinPath(p->dir, im.file));
                if (d && d->frames() > 0) impulseCache_[std::string(id)] = d;
                return d;
            }
    return nullptr;
}

} // namespace ohm

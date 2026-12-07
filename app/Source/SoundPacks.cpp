#include "SoundPacks.h"

#include "ohm/Engine.h"
#include "ohm/Json.h"
#include "ohm/SoundPacks.h"

#include <algorithm>

namespace {

constexpr const char* kRepoSounds = "https://raw.githubusercontent.com/singpentinkhappy/ohmpacks/main/sounds/";

bool safeName(const juce::String& s)
{
    return s.isNotEmpty() && !s.contains("..") && !s.containsAnyOf("/\\:") && s.length() < 120;
}

std::vector<juce::File> packFoldersIn(const juce::File& root)
{
    std::vector<juce::File> out;
    if (!root.isDirectory()) return out;
    for (const auto& d : root.findChildFiles(juce::File::findDirectories, false))
        if (d.getChildFile("pack.json").existsAsFile()) out.push_back(d);
    std::sort(out.begin(), out.end(), [](const juce::File& a, const juce::File& b) { return a.getFileName() < b.getFileName(); });
    return out;
}

bool readPack(const juce::File& dir, ohm::SoundPack& pack)
{
    const auto text = dir.getChildFile("pack.json").loadFileAsString();
    std::string error;
    if (!ohm::parseSoundPack(text.toStdString(), dir.getFullPathName().toStdString(), pack, &error)) {
        DBG("Sound pack " << dir.getFullPathName() << ": " << error);
        return false;
    }
    juce::int64 bytes = 0;
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false)) bytes += f.getSize();
    pack.bytes = bytes;
    return true;
}

} // namespace

static std::atomic<SoundPackManager*> currentManager{nullptr}; // the one that gets the load requests

SoundPackManager::SoundPackManager() : juce::Thread("OHMPACKS sound packs")
{
    // Decoding happens inside the library's lock, one file at a time.
    ohm::SoundLibrary::get().setLoader([](const std::string& path) -> std::shared_ptr<const ohm::AudioData> {
        static juce::AudioFormatManager formats; // only used inside the library's lock
        if (formats.getNumKnownFormats() == 0) formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(juce::File(juce::String::fromUTF8(path.c_str()))));
        if (!reader || reader->lengthInSamples <= 0) return nullptr;
        const auto frames = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, static_cast<juce::int64>(reader->sampleRate * 60)));
        juce::AudioBuffer<float> buf(static_cast<int>(std::max(1u, std::min(2u, reader->numChannels))), frames);
        reader->read(&buf, 0, frames, 0, true, buf.getNumChannels() > 1);
        auto d = std::make_shared<ohm::AudioData>();
        d->sampleRate = reader->sampleRate;
        d->left.assign(buf.getReadPointer(0), buf.getReadPointer(0) + frames);
        if (buf.getNumChannels() > 1) // packs are mono; a stereo file is folded down to save memory
            for (int i = 0; i < frames; ++i) d->left[static_cast<size_t>(i)] = 0.5f * (d->left[static_cast<size_t>(i)] + buf.getSample(1, i));
        return d;
    });
    // Never decode on the UI thread: songs play synthesized until the samples are ready.
    currentManager = this;
    ohm::SoundLibrary::get().setDeferredLoading([this](const std::string& id) {
        {
            const juce::ScopedLock sl(queueLock);
            queue.addIfNotAlreadyThere(juce::String::fromUTF8(id.c_str()));
        }
        decoding = true;
        notify();
    });
    ohm::SoundLibrary::get().setEnabled(useRecorded());
    startThread(juce::Thread::Priority::low);
}

SoundPackManager::~SoundPackManager()
{
    *alive = false;
    stopping = true;
    signalThreadShouldExit();
    notify();
    SoundPackManager* self = this;
    if (currentManager.compare_exchange_strong(self, nullptr))
        ohm::SoundLibrary::get().setDeferredLoading(nullptr); // other sessions decode on first use
    // Wait for the thread instead of killing it: a killed thread could die while it
    // holds the sound library's lock, which crashed the app (seen on the iOS
    // simulator). The decode stops at the next file, so this wait is short.
    stopThread(-1);
}

juce::PropertiesFile& SoundPackManager::settings()
{
    if (!props) {
        juce::PropertiesFile::Options o;
        o.applicationName = "OHMPACKS";
        o.folderName = "OHMPACKS";
        o.filenameSuffix = "settings";
        o.osxLibrarySubFolder = "Application Support";
        props = std::make_unique<juce::PropertiesFile>(o);
    }
    return *props;
}

bool SoundPackManager::useRecorded() { return settings().getBoolValue("useRecordedInstruments", true); }

void SoundPackManager::setUseRecorded(bool on)
{
    settings().setValue("useRecordedInstruments", on);
    settings().saveIfNeeded();
    ohm::SoundLibrary::get().setEnabled(on);
}

juce::Array<juce::File> SoundPackManager::bundledFolders()
{
    juce::Array<juce::File> out;
    if (auto env = juce::SystemStats::getEnvironmentVariable("OHM_SOUNDS", {}); env.isNotEmpty()) out.add(juce::File(env));
    const auto exe = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    const auto app = juce::File::getSpecialLocation(juce::File::currentApplicationFile);
    out.add(exe.getSiblingFile("Sounds"));                                   // Windows, Linux, build folders
    out.add(app.getChildFile("Contents").getChildFile("Resources").getChildFile("Sounds")); // macOS bundle
    out.add(app.getChildFile("Sounds"));                                    // iOS bundle
    out.add(exe.getParentDirectory().getParentDirectory().getChildFile("share").getChildFile("ohmpacks").getChildFile("Sounds")); // AppImage
    return out;
}

juce::File SoundPackManager::userFolder()
{
    auto base = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    base = base.getChildFile("Application Support");
   #endif
    return base.getChildFile("OHMPACKS").getChildFile("Sounds");
}

juce::String SoundPackManager::indexUrl() { return juce::String(kRepoSounds) + "index.json"; }

juce::String SoundPackManager::fileUrl(const juce::String& packId, const juce::String& file)
{
    return juce::String(kRepoSounds) + packId + "/" + juce::URL::addEscapeChars(file, false);
}

void SoundPackManager::scan()
{
    auto& lib = ohm::SoundLibrary::get();
    std::vector<juce::File> dirs;
    for (const auto& root : bundledFolders())
        for (auto& d : packFoldersIn(root))
            if (std::none_of(dirs.begin(), dirs.end(), [&](const juce::File& x) { return x == d; })) dirs.push_back(d);
    for (auto& d : packFoldersIn(userFolder())) dirs.push_back(d); // last: a downloaded pack replaces the bundled one
    for (const auto& d : dirs) {
        ohm::SoundPack pack;
        if (!readPack(d, pack)) continue;
        // Keep what is registered already (its decoded samples stay), and the newer of a
        // bundled and a downloaded copy.
        bool skip = false;
        for (const auto& have : lib.packs())
            if (have.id == pack.id && (have.dir == pack.dir || have.version > pack.version)) skip = true;
        if (!skip) lib.addPack(std::move(pack));
    }
}

void SoundPackManager::loadNow(const std::vector<std::string>& ids)
{
    ohm::SoundLibrary::get().preload(ids);
}

bool SoundPackManager::busy() const { return decoding.load(); }

void SoundPackManager::run()
{
    while (!threadShouldExit()) {
        juce::String next;
        {
            const juce::ScopedLock sl(queueLock);
            if (!queue.isEmpty()) { next = queue[0]; queue.remove(0); }
        }
        if (next.isEmpty()) {
            if (decoding.exchange(false)) {
                juce::MessageManager::callAsync([this, token = alive] {
                    if (*token && onInstrumentsLoaded) onInstrumentsLoaded();
                });
            }
            wait(-1);
            continue;
        }
        ohm::SoundLibrary::get().preload({next.toStdString()}, &stopping);
    }
}

std::vector<SoundPackManager::Available> SoundPackManager::installed() const
{
    std::vector<Available> out;
    const auto user = userFolder().getFullPathName();
    for (const auto& p : ohm::SoundLibrary::get().packs()) {
        Available a;
        a.id = juce::String::fromUTF8(p.id.c_str());
        a.name = juce::String::fromUTF8(p.name.c_str());
        a.version = a.installedVersion = p.version;
        a.bytes = p.bytes;
        a.downloaded = juce::String::fromUTF8(p.dir.c_str()).startsWith(user);
        out.push_back(a);
    }
    return out;
}

void SoundPackManager::fetchIndex(std::function<void(bool, std::vector<Available>)> done)
{
    auto have = installed();
    juce::Thread::launch([done = std::move(done), have, token = alive] {
        int status = 0;
        auto in = juce::URL(indexUrl()).createInputStream(
            juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                .withExtraHeaders("User-Agent: OHMPACKS-sound-packs")
                .withConnectionTimeoutMs(10000)
                .withStatusCode(&status));
        std::vector<Available> list;
        bool ok = false;
        if (in != nullptr && status == 200) {
            ohm::Json root;
            if (ohm::Json::parse(in->readEntireStreamAsString().toStdString(), root) && root["format"].integer(0) == 1) {
                ok = true;
                for (const auto& pj : root["packs"].items()) {
                    Available a;
                    a.id = juce::String::fromUTF8(pj["id"].string("").c_str());
                    a.name = juce::String::fromUTF8(pj["name"].string("").c_str());
                    a.version = pj["version"].integer(1);
                    a.bytes = static_cast<juce::int64>(pj["bytes"].number(0));
                    for (const auto& f : pj["files"].items()) {
                        const auto name = juce::String::fromUTF8(f.string("").c_str());
                        if (safeName(name)) a.files.add(name);
                    }
                    if (!safeName(a.id) || !a.files.contains("pack.json")) continue;
                    for (const auto& h : have)
                        if (h.id == a.id) { a.installedVersion = h.installedVersion; a.downloaded = h.downloaded; }
                    list.push_back(a);
                }
            }
        }
        if (!ok) list = have; // offline: show what is installed
        juce::MessageManager::callAsync([done, ok, list, token] { if (*token) done(ok, list); });
    });
}

void SoundPackManager::download(const Available& pack, std::function<void(float)> progress, std::function<void(bool, juce::String)> done)
{
    juce::Thread::launch([this, pack, progress = std::move(progress), done = std::move(done), token = alive] {
        auto report = [&](bool ok, juce::String why) {
            juce::MessageManager::callAsync([done, ok, why, token] { if (*token) done(ok, why); });
        };
        const auto target = userFolder().getChildFile(pack.id);
        const auto partial = userFolder().getChildFile(pack.id + ".partial");
        partial.deleteRecursively();
        if (!partial.createDirectory()) { report(false, "Could not create " + partial.getFullPathName()); return; }
        juce::int64 got = 0;
        for (int i = 0; i < pack.files.size(); ++i) {
            if (!*token) return;
            const auto& name = pack.files[i];
            int status = 0;
            auto in = juce::URL(fileUrl(pack.id, name)).createInputStream(
                juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                    .withExtraHeaders("User-Agent: OHMPACKS-sound-packs")
                    .withConnectionTimeoutMs(15000)
                    .withStatusCode(&status));
            if (in == nullptr || status != 200) {
                partial.deleteRecursively();
                report(false, "Download failed (" + name + ", status " + juce::String(status) + ")");
                return;
            }
            juce::MemoryBlock data;
            in->readIntoMemoryBlock(data);
            if (!partial.getChildFile(name).replaceWithData(data.getData(), data.getSize())) {
                partial.deleteRecursively();
                report(false, "Could not write " + name);
                return;
            }
            got += static_cast<juce::int64>(data.getSize());
            const float frac = pack.bytes > 0 ? static_cast<float>(got) / static_cast<float>(pack.bytes) : static_cast<float>(i + 1) / static_cast<float>(pack.files.size());
            juce::MessageManager::callAsync([progress, frac, token] { if (*token && progress) progress(std::min(1.0f, frac)); });
        }
        ohm::SoundPack check;
        if (!readPack(partial, check)) { partial.deleteRecursively(); report(false, "The downloaded pack is not valid."); return; }
        target.deleteRecursively();
        if (!partial.moveFileTo(target)) { report(false, "Could not install the pack."); return; }
        juce::MessageManager::callAsync([this, done, token, target] {
            if (!*token) return;
            ohm::SoundPack p;
            if (readPack(target, p)) ohm::SoundLibrary::get().addPack(std::move(p));
            done(true, {});
            if (onInstrumentsLoaded) onInstrumentsLoaded();
        });
    });
}

bool SoundPackManager::remove(const juce::String& packId)
{
    if (!safeName(packId)) return false;
    const auto dir = userFolder().getChildFile(packId);
    if (!dir.isDirectory()) return false;
    ohm::SoundLibrary::get().removePack(packId.toStdString());
    const bool ok = dir.deleteRecursively();
    scan(); // a bundled copy of the same pack comes back
    if (onInstrumentsLoaded) onInstrumentsLoaded();
    return ok;
}

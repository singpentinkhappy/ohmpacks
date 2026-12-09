#include "Mp3Encoder.h"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace mp3 {
namespace {

using lame_t = void*;

struct Lame {
    juce::DynamicLibrary lib;
    juce::String path;
    lame_t (*init)() = nullptr;
    int (*close)(lame_t) = nullptr;
    int (*setNumChannels)(lame_t, int) = nullptr;
    int (*setInSampleRate)(lame_t, int) = nullptr;
    int (*setOutSampleRate)(lame_t, int) = nullptr;
    int (*setBrate)(lame_t, int) = nullptr;
    int (*setMode)(lame_t, int) = nullptr;
    int (*setQuality)(lame_t, int) = nullptr;
    int (*setVbr)(lame_t, int) = nullptr;
    void (*setWriteId3Automatic)(lame_t, int) = nullptr;
    int (*setBWriteVbrTag)(lame_t, int) = nullptr;
    int (*initParams)(lame_t) = nullptr;
    int (*encodeFloat)(lame_t, const float*, const float*, int, unsigned char*, int) = nullptr;
    int (*flush)(lame_t, unsigned char*, int) = nullptr;
    size_t (*lametagFrame)(lame_t, unsigned char*, size_t) = nullptr;
    void (*id3Init)(lame_t) = nullptr;
    void (*id3V2Only)(lame_t) = nullptr;
    void (*id3Title)(lame_t, const char*) = nullptr;
    void (*id3Artist)(lame_t, const char*) = nullptr;
    size_t (*id3v2Tag)(lame_t, unsigned char*, size_t) = nullptr;
    const char* (*getVersion)() = nullptr;
    bool ok = false;
};

juce::StringArray libraryNames()
{
   #if JUCE_WINDOWS
    return {"libmp3lame.dll", "mp3lame.dll", "lame_enc.dll"};
   #elif JUCE_IOS
    return {"mp3lame.framework/mp3lame"};
   #elif JUCE_MAC
    return {"libmp3lame.dylib", "libmp3lame.0.dylib"};
   #else
    return {"libmp3lame.so", "libmp3lame.so.0"};
   #endif
}

juce::Array<juce::File> searchFolders()
{
    juce::Array<juce::File> out;
    if (auto env = juce::SystemStats::getEnvironmentVariable("OHM_LAME", {}); env.isNotEmpty()) {
        const juce::File f(env);
        out.add(f.isDirectory() ? f : f.getParentDirectory());
    }
    const auto exe = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    const auto app = juce::File::getSpecialLocation(juce::File::currentApplicationFile);
    out.add(exe.getParentDirectory());                                              // Windows, Linux, build folders
    out.add(app.getChildFile("Contents").getChildFile("Frameworks"));                // macOS bundle
    out.add(app.getChildFile("Frameworks"));                                         // iPhone / iPad bundle
    out.add(exe.getParentDirectory().getParentDirectory().getChildFile("lib"));      // AppImage (usr/bin -> usr/lib)
    return out;
}

template <typename F>
bool bind(Lame& l, F& fn, const char* name)
{
    fn = reinterpret_cast<F>(l.lib.getFunction(name));
    return fn != nullptr;
}

bool bindAll(Lame& l)
{
    bool ok = true;
    ok &= bind(l, l.init, "lame_init");
    ok &= bind(l, l.close, "lame_close");
    ok &= bind(l, l.setNumChannels, "lame_set_num_channels");
    ok &= bind(l, l.setInSampleRate, "lame_set_in_samplerate");
    ok &= bind(l, l.setOutSampleRate, "lame_set_out_samplerate");
    ok &= bind(l, l.setBrate, "lame_set_brate");
    ok &= bind(l, l.setMode, "lame_set_mode");
    ok &= bind(l, l.setQuality, "lame_set_quality");
    ok &= bind(l, l.setVbr, "lame_set_VBR");
    ok &= bind(l, l.setWriteId3Automatic, "lame_set_write_id3tag_automatic");
    ok &= bind(l, l.setBWriteVbrTag, "lame_set_bWriteVbrTag");
    ok &= bind(l, l.initParams, "lame_init_params");
    ok &= bind(l, l.encodeFloat, "lame_encode_buffer_ieee_float");
    ok &= bind(l, l.flush, "lame_encode_flush");
    ok &= bind(l, l.lametagFrame, "lame_get_lametag_frame");
    ok &= bind(l, l.id3Init, "id3tag_init");
    ok &= bind(l, l.id3V2Only, "id3tag_v2_only");
    ok &= bind(l, l.id3Title, "id3tag_set_title");
    ok &= bind(l, l.id3Artist, "id3tag_set_artist");
    ok &= bind(l, l.id3v2Tag, "lame_get_id3v2_tag");
    ok &= bind(l, l.getVersion, "get_lame_version");
    return ok;
}

Lame& lame()
{
    static Lame l;
    static std::once_flag once;
    std::call_once(once, [] {
        auto tryOpen = [](const juce::String& name) {
            if (!l.lib.open(name)) return false;
            if (bindAll(l)) { l.path = name; l.ok = true; return true; }
            l.lib.close();
            return false;
        };
        for (const auto& dir : searchFolders())
            for (const auto& name : libraryNames())
                if (const auto f = dir.getChildFile(name); f.existsAsFile() && tryOpen(f.getFullPathName())) return;
       #if JUCE_LINUX || JUCE_ANDROID
        // Android: the library ships in the APK's lib/<abi>/ and loads by name.
        // Linux: a libmp3lame installed with the system (apt install libmp3lame0) works too.
        for (const auto& name : libraryNames())
            if (tryOpen(name)) return;
       #endif
    });
    return l;
}

// ID3 text is Latin-1 in LAME's simple setters: keep only what fits.
std::string latin1(const juce::String& s)
{
    std::string out;
    for (auto c : s) out += (c >= 32 && c < 256) ? static_cast<char>(c) : '?';
    return out;
}

} // namespace

bool available() { return lame().ok; }
juce::String libraryPath() { return lame().path; }
juce::String version() { return available() ? juce::String(lame().getVersion()) : juce::String(); }

int outputRate(double sr)
{
    const int r = static_cast<int>(std::lround(sr));
    if (r == 32000 || r == 44100 || r == 48000) return r;
    if (r % 44100 == 0) return 44100;
    return r < 40000 ? 32000 : 48000;
}

bool encode(const juce::File& target, double sampleRate, const std::vector<float>& left, const std::vector<float>& right,
            const Options& o, juce::String& error)
{
    auto& l = lame();
    if (!l.ok) { error = "MP3 needs the LAME library (libmp3lame), which was not found next to the app."; return false; }
    static std::mutex encodeLock; // one encode at a time keeps memory low on phones and is plenty fast
    const std::lock_guard<std::mutex> lock(encodeLock);

    std::unique_ptr<void, int (*)(lame_t)> gf(l.init(), l.close);
    if (!gf) { error = "LAME could not start."; return false; }
    lame_t g = gf.get();
    l.setNumChannels(g, 2);
    l.setInSampleRate(g, static_cast<int>(std::lround(sampleRate)));
    l.setOutSampleRate(g, outputRate(sampleRate));
    l.setVbr(g, 0);                  // vbr_off: constant bit rate
    l.setBrate(g, std::clamp(o.kbps, 32, 320));
    l.setMode(g, 1);                 // joint stereo
    l.setQuality(g, 2);              // near-best (0 = slowest), the usual choice for music
    l.setBWriteVbrTag(g, 1);         // LAME/Xing frame: length and gapless info
    l.setWriteId3Automatic(g, 0);    // the tag is written here, before the audio
    l.id3Init(g);
    l.id3V2Only(g);
    if (o.title.isNotEmpty()) l.id3Title(g, latin1(o.title).c_str());
    if (o.artist.isNotEmpty()) l.id3Artist(g, latin1(o.artist).c_str());
    if (l.initParams(g) < 0) { error = "LAME cannot encode " + juce::String(sampleRate / 1000.0, 1) + " kHz audio."; return false; }

    target.deleteFile();
    juce::FileOutputStream out(target);
    if (!out.openedOk()) { error = "Could not write " + target.getFullPathName(); return false; }

    std::vector<unsigned char> tag(l.id3v2Tag(g, nullptr, 0));
    if (!tag.empty()) {
        l.id3v2Tag(g, tag.data(), tag.size());
        out.write(tag.data(), tag.size());
    }
    const auto audioStart = out.getPosition();

    const size_t frames = std::min(left.size(), right.size());
    constexpr int block = 8192;
    std::vector<unsigned char> buf(static_cast<size_t>(block * 5 / 4 + 7200));
    for (size_t pos = 0; pos < frames; pos += block) {
        const int n = static_cast<int>(std::min<size_t>(block, frames - pos));
        const int bytes = l.encodeFloat(g, left.data() + pos, right.data() + pos, n, buf.data(), static_cast<int>(buf.size()));
        if (bytes < 0) { error = "MP3 encoding failed (LAME error " + juce::String(bytes) + ")."; return false; }
        if (bytes > 0 && !out.write(buf.data(), static_cast<size_t>(bytes))) { error = "Could not write " + target.getFullPathName(); return false; }
    }
    const int tail = l.flush(g, buf.data(), static_cast<int>(buf.size()));
    if (tail > 0) out.write(buf.data(), static_cast<size_t>(tail));

    // The first frame holds the LAME tag: fill it in now that the length is known.
    const size_t tagBytes = l.lametagFrame(g, buf.data(), buf.size());
    if (tagBytes > 0 && tagBytes <= buf.size()) {
        const auto end = out.getPosition();
        out.setPosition(audioStart);
        out.write(buf.data(), tagBytes);
        out.setPosition(end);
    }
    out.flush();
    if (out.getStatus().failed()) { error = out.getStatus().getErrorMessage(); return false; }
    return true;
}

} // namespace mp3

#include "NaturalVoices.h"

#include "ohm/NaturalText.h"
#include "ohm/Vocal.h"

#include <juce_cryptography/juce_cryptography.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <random>

#ifndef OHM_NATURAL_VOICES
 #define OHM_NATURAL_VOICES 0
#endif

#if OHM_NATURAL_VOICES
 #ifndef NOMINMAX
  #define NOMINMAX 1 // bzlib.h includes windows.h on Windows: no min/max macros
 #endif
 #include <bzlib.h>
 #include <onnxruntime_cxx_api.h>
#endif

namespace {

// Supertonic 3 with 8-bit weights, as packaged by the sherpa-onnx project. The
// checksum pins the exact file.
[[maybe_unused]] constexpr const char* kArchiveUrl =
    "https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/sherpa-onnx-supertonic-3-tts-int8-2026-05-11.tar.bz2";
[[maybe_unused]] constexpr const char* kArchiveSha256 = "82fa96f91c4ef8abaae3a14a3f4153facf88bed821d1f7331cec2700f432c427";
constexpr juce::int64 kArchiveBytes = 128774318;

struct VoiceFile { const char* name; juce::int64 bytes; };
constexpr VoiceFile kFiles[] = {
    {"duration_predictor.int8.onnx", 3700147}, {"text_encoder.int8.onnx", 36416150}, {"vector_estimator.int8.onnx", 78400833},
    {"vocoder.int8.onnx", 25991073},           {"unicode_indexer.bin", 262144},      {"voice.bin", 517168},
    {"LICENSE", 1070},
};

} // namespace

bool NaturalVoices::supported() noexcept { return OHM_NATURAL_VOICES != 0; }
juce::int64 NaturalVoices::downloadBytes() noexcept { return kArchiveBytes; }
juce::String NaturalVoices::licenseUrl() { return "https://huggingface.co/supertone-oss-archive/supertonic-3/blob/main/LICENSE"; }

juce::String NaturalVoices::licenseSummary()
{
    return "The voices are Supertonic 3 by Supertone Inc., free to use, also in music you sell, under the OpenRAIL-M license. "
           "It asks that you do not use them to deceive or harm anyone, to pass as a real person without their consent, "
           "or for anything unlawful, and that you say so when published speech is computer-generated.";
}

juce::File NaturalVoices::folder()
{
    if (auto env = juce::SystemStats::getEnvironmentVariable("OHM_VOICES", {}); env.isNotEmpty()) return juce::File(env);
    auto base = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    base = base.getChildFile("Application Support");
   #endif
    return base.getChildFile("OHMPACKS").getChildFile("Voices").getChildFile("supertonic-3");
}

bool NaturalVoices::installedIn(const juce::File& dir)
{
    return std::all_of(std::begin(kFiles), std::end(kFiles), [&](const VoiceFile& f) { return dir.getChildFile(f.name).getSize() == f.bytes; });
}

// ------------------------------------------------------------------ the model

#if OHM_NATURAL_VOICES

struct NaturalVoices::Model {
    static constexpr int kRate = 44100;
    static constexpr int kSamplesPerFrame = 512 * 6; // vocoder hop x latent frames packed into one
    static constexpr int kLatent = 24 * 6;
    static constexpr int kSteps = 8;                 // denoising steps: 5 is audibly rougher, 10 is not better

    explicit Model(const juce::File& d) : dir(d), env(ORT_LOGGING_LEVEL_ERROR, "OHMPACKS")
    {
        Ort::SessionOptions o;
        o.SetIntraOpNumThreads(juce::jlimit(1, 6, juce::SystemStats::getNumPhysicalCpus() - 1)); // leave one for the audio
        o.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        auto open = [&](const char* name) {
            const auto path = dir.getChildFile(name).getFullPathName();
           #if JUCE_WINDOWS
            return Ort::Session(env, path.toWideCharPointer(), o);
           #else
            return Ort::Session(env, path.toRawUTF8(), o);
           #endif
        };
        duration = open("duration_predictor.int8.onnx");
        encoder = open("text_encoder.int8.onnx");
        estimator = open("vector_estimator.int8.onnx");
        vocoder = open("vocoder.int8.onnx");

        juce::MemoryBlock ids, voices;
        dir.getChildFile("unicode_indexer.bin").loadFileAsData(ids);
        dir.getChildFile("voice.bin").loadFileAsData(voices);
        indexer.resize(ids.getSize() / sizeof(int32_t));
        std::memcpy(indexer.data(), ids.getData(), indexer.size() * sizeof(int32_t));
        // Six sizes, then every voice's style for the text encoder, then for the durations.
        int64_t dims[6] = {};
        if (voices.getSize() >= sizeof(dims)) std::memcpy(dims, voices.getData(), sizeof(dims));
        const std::array<int64_t, 6> expected{10, 50, 256, 10, 8, 16};
        if (!std::equal(expected.begin(), expected.end(), dims) || voices.getSize() != sizeof(dims) + (10 * 50 * 256 + 10 * 8 * 16) * sizeof(float))
            throw std::runtime_error("the voice file is damaged");
        styleText.resize(10 * 50 * 256);
        styleDuration.resize(10 * 8 * 16);
        const auto* p = static_cast<const char*>(voices.getData()) + sizeof(dims);
        std::memcpy(styleText.data(), p, styleText.size() * sizeof(float));
        std::memcpy(styleDuration.data(), p + styleText.size() * sizeof(float), styleDuration.size() * sizeof(float));
    }

    // One chunk of text to 44.1 kHz audio; empty when stopped or nothing in it is known to the model.
    std::vector<float> speak(const std::vector<uint16_t>& characters, int voice, double rate, std::mt19937& random,
                             const std::atomic<bool>& stop, const std::function<void(float)>& progress)
    {
        std::vector<int64_t> ids;
        for (const auto c : characters)
            if (c < indexer.size() && indexer[c] >= 0) ids.push_back(indexer[c]); // characters it never learned are left out
        if (ids.empty()) return {};
        const auto n = static_cast<int64_t>(ids.size());
        std::vector<float> textMask(ids.size(), 1.0f);
        auto idsT = tensor(ids, {1, n});
        auto maskT = tensor(textMask, {1, 1, n});
        auto durationStyle = tensor(styleDuration.data() + voice * 8 * 16, 8 * 16, {1, 8, 16});
        auto textStyle = tensor(styleText.data() + voice * 50 * 256, 50 * 256, {1, 50, 256});

        const auto seconds = run(duration, {"text_ids", "style_dp", "text_mask"}, {&idsT, &durationStyle, &maskT}, "duration");
        const float predicted = seconds.GetTensorData<float>()[0];
        if (!std::isfinite(predicted) || predicted <= 0) throw std::runtime_error("the text could not be timed");
        const auto samples = static_cast<int64_t>(juce::jlimit(0.1, 120.0, static_cast<double>(predicted) / rate) * kRate);
        const int64_t frames = (samples + kSamplesPerFrame - 1) / kSamplesPerFrame;

        auto text = run(encoder, {"text_ids", "style_ttl", "text_mask"}, {&idsT, &textStyle, &maskT}, "text_emb");
        std::vector<float> latent(static_cast<size_t>(kLatent * frames)), latentMask(static_cast<size_t>(frames), 1.0f);
        std::normal_distribution<float> noise;
        for (auto& v : latent) v = noise(random);
        auto latentT = tensor(latent, {1, kLatent, frames});
        auto latentMaskT = tensor(latentMask, {1, 1, frames});
        std::vector<float> step{0.0f}, total{static_cast<float>(kSteps)};
        auto stepT = tensor(step, {1});
        auto totalT = tensor(total, {1});
        for (int s = 0; s < kSteps; ++s) {
            if (stop) return {};
            step[0] = static_cast<float>(s);
            const auto next = run(estimator, {"noisy_latent", "text_emb", "style_ttl", "latent_mask", "text_mask", "current_step", "total_step"},
                                  {&latentT, &text, &textStyle, &latentMaskT, &maskT, &stepT, &totalT}, "denoised_latent");
            if (next.GetTensorTypeAndShapeInfo().GetElementCount() != latent.size()) throw std::runtime_error("unexpected model output");
            std::copy_n(next.GetTensorData<float>(), latent.size(), latent.begin());
            progress(static_cast<float>(s + 1) / static_cast<float>(kSteps + 1));
        }
        const auto wave = run(vocoder, {"latent"}, {&latentT}, "wav_tts");
        const auto made = std::min(static_cast<size_t>(samples), wave.GetTensorTypeAndShapeInfo().GetElementCount());
        const float* w = wave.GetTensorData<float>();
        return {w, w + made};
    }

    const juce::File dir;

private:
    template <typename T> Ort::Value tensor(T* data, size_t count, std::vector<int64_t> shape)
    {
        return Ort::Value::CreateTensor<T>(memory, data, count, shape.data(), shape.size());
    }
    template <typename T> Ort::Value tensor(std::vector<T>& v, std::vector<int64_t> shape) { return tensor(v.data(), v.size(), std::move(shape)); }
    static Ort::Value run(Ort::Session& s, const std::vector<const char*>& names, const std::vector<Ort::Value*>& inputs, const char* output)
    {
        std::vector<const OrtValue*> raw;
        for (const auto* v : inputs) raw.push_back(*v);
        OrtValue* out = nullptr;
        Ort::ThrowOnError(Ort::GetApi().Run(s, nullptr, names.data(), raw.data(), raw.size(), &output, 1, &out));
        return Ort::Value(out);
    }

    Ort::Env env;
    Ort::MemoryInfo memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    Ort::Session duration{nullptr}, encoder{nullptr}, estimator{nullptr}, vocoder{nullptr};
    std::vector<int32_t> indexer;
    std::vector<float> styleText, styleDuration;
};

std::shared_ptr<ohm::AudioData> NaturalVoices::speakNow(const juce::File& voices, const std::string& text, const NaturalSpeechSettings& settings,
                                                        const std::function<void(float)>& progress, juce::String& error)
{
    const auto* voice = ohm::findNaturalVoice(settings.voice);
    if (voice == nullptr || ohm::findNaturalLanguage(settings.language) == nullptr) { error = "This voice or language is not available."; return nullptr; }
    const auto chunks = ohm::naturalChunks(text, settings.language);
    if (chunks.empty()) { error = "There are no words to speak."; return nullptr; }
    if (!installedIn(voices)) { error = "The natural voices are not downloaded yet."; return nullptr; }
    try {
        std::shared_ptr<Model> m;
        {
            const juce::ScopedLock sl(modelLock);
            if (!model || model->dir != voices) model = std::make_shared<Model>(voices);
            m = model;
        }
        auto audio = std::make_shared<ohm::AudioData>();
        audio->sampleRate = Model::kRate;
        auto& out = audio->left;
        // The same text, voice and settings always give the same take.
        std::mt19937 random(static_cast<uint32_t>(juce::String::fromUTF8(text.c_str()).hash()));
        const double rate = juce::jlimit(0.5, 2.0, settings.rate);
        for (size_t i = 0; i < chunks.size(); ++i) {
            const auto part = m->speak(ohm::naturalCharacters(chunks[i], settings.language), voice->index, rate, random, stopping, [&](float f) {
                if (progress) progress((static_cast<float>(i) + f) / static_cast<float>(chunks.size()));
            });
            if (stopping) { error = "Cancelled."; return nullptr; }
            if (!out.empty() && !part.empty()) out.insert(out.end(), static_cast<size_t>(0.25 / rate * Model::kRate), 0.0f); // a breath between chunks
            out.insert(out.end(), part.begin(), part.end());
        }
        float peak = 0;
        for (const float x : out) peak = std::max(peak, std::fabs(x));
        if (peak < 1.0e-4f) { error = "These voices cannot read this text. Is the right language chosen?"; return nullptr; }
        if (std::fabs(settings.pitch) > 0.01) {
            const auto track = ohm::trackPitch(*audio);
            const std::vector<float> ratios(track.hz.size(), static_cast<float>(std::exp2(settings.pitch / 12.0)));
            *audio = ohm::transformVoice(*audio, track, ratios, 0.0, {});
            peak = 0;
            for (const float x : audio->left) peak = std::max(peak, std::fabs(x));
        }
        const float gain = 0.7079f / std::max(peak, 1.0e-4f); // peak at -3 dBFS, like the formant voice
        for (auto& x : audio->left) x *= gain;
        return audio;
    } catch (const std::exception& e) {
        error = "The natural voice stopped: " + juce::String::fromUTF8(e.what());
        return nullptr;
    }
}

bool NaturalVoices::install(const juce::File& archive, const juce::File& target, const std::atomic<bool>& stop, juce::String& error)
{
    const auto fail = [&](const juce::String& why) { error = why; return false; };
    if (archive.getSize() != kArchiveBytes || !juce::SHA256(archive).toHexString().equalsIgnoreCase(kArchiveSha256))
        return fail("The download is damaged. Please try again.");

    const auto partial = target.getSiblingFile(target.getFileName() + ".partial");
    partial.deleteRecursively();
    if (!partial.createDirectory()) return fail("Could not create " + partial.getFullPathName());
    const auto giveUp = [&](const juce::String& why) { partial.deleteRecursively(); return fail(why); };

    // A tar inside bzip2. Only the files listed above are written, by their plain names.
    juce::FileInputStream in(archive);
    bz_stream bz{};
    if (!in.openedOk() || BZ2_bzDecompressInit(&bz, 0, 0) != BZ_OK) return giveUp("Could not read the download.");
    struct Closer { bz_stream& s; ~Closer() { BZ2_bzDecompressEnd(&s); } } closer{bz};
    std::vector<char> packed(1 << 16), data(1 << 18);
    bool ended = false, broken = false;
    // Fills dst with up to n unpacked bytes.
    const auto read = [&](char* dst, size_t n) {
        bz.next_out = dst;
        bz.avail_out = static_cast<unsigned>(n);
        while (bz.avail_out > 0 && !ended && !broken) {
            if (bz.avail_in == 0) {
                const int got = in.read(packed.data(), static_cast<int>(packed.size()));
                if (got <= 0) { broken = true; break; }
                bz.next_in = packed.data();
                bz.avail_in = static_cast<unsigned>(got);
            }
            const int r = BZ2_bzDecompress(&bz);
            if (r == BZ_STREAM_END) ended = true;
            else if (r != BZ_OK) broken = true;
        }
        return n - bz.avail_out;
    };
    std::array<char, 512> header{};
    while (read(header.data(), header.size()) == header.size() && header[0] != 0) {
        const auto name = juce::String::fromUTF8(header.data(), static_cast<int>(strnlen(header.data(), 100))).fromLastOccurrenceOf("/", false, false);
        const auto size = static_cast<juce::int64>(std::strtoull(std::string(header.data() + 124, 12).c_str(), nullptr, 8));
        const bool isFile = header[156] == '0' || header[156] == 0;
        const bool wanted = isFile && std::any_of(std::begin(kFiles), std::end(kFiles), [&](const VoiceFile& f) { return name == f.name && size == f.bytes; });
        std::unique_ptr<juce::FileOutputStream> out;
        if (wanted) {
            out = std::make_unique<juce::FileOutputStream>(partial.getChildFile(name));
            if (!out->openedOk()) return giveUp("Could not write " + name);
        }
        for (juce::int64 left = size; left > 0;) {
            if (stop) return giveUp("Cancelled.");
            const auto n = static_cast<size_t>(std::min<juce::int64>(left, static_cast<juce::int64>(data.size())));
            if (read(data.data(), n) != n) return giveUp("The download is damaged. Please try again.");
            if (out && !out->write(data.data(), n)) return giveUp("Could not write " + name + " (is the disk full?)");
            left -= static_cast<juce::int64>(n);
        }
        if (out) {
            out->flush();
            if (out->getStatus().failed()) return giveUp("Could not write " + name + " (is the disk full?)");
        }
        if (const auto pad = static_cast<size_t>((512 - size % 512) % 512); pad > 0 && read(data.data(), pad) != pad) break;
    }
    if (!installedIn(partial)) return giveUp("The download is incomplete. Please try again.");
    target.deleteRecursively();
    if (!partial.moveFileTo(target)) return giveUp("Could not install the voices in " + target.getFullPathName());
    return true;
}

#else // no ONNX Runtime in this build

struct NaturalVoices::Model {};

std::shared_ptr<ohm::AudioData> NaturalVoices::speakNow(const juce::File&, const std::string&, const NaturalSpeechSettings&,
                                                        const std::function<void(float)>&, juce::String& error)
{
    error = "The natural voices are not available on this device.";
    return nullptr;
}

bool NaturalVoices::install(const juce::File&, const juce::File&, const std::atomic<bool>&, juce::String& error)
{
    error = "The natural voices are not available on this device.";
    return false;
}

#endif

// ------------------------------------------------------------------ jobs

NaturalVoices::NaturalVoices() : juce::Thread("OHMPACKS natural voices") {}

NaturalVoices::~NaturalVoices()
{
    *alive = false;
    cancel();
    stopThread(-1); // ends at the next denoising step or download block, never killed
}

void NaturalVoices::cancel()
{
    stopping = true;
    const juce::ScopedLock sl(streamLock);
    if (stream != nullptr) stream->cancel();
}

bool NaturalVoices::start(std::function<void()> work)
{
    if (working.exchange(true)) return false;
    waitForThreadToExit(-1); // the previous job has finished; its thread may still be closing
    stopping = false;
    job = std::move(work);
    startThread();
    return true;
}

void NaturalVoices::run()
{
    auto work = std::move(job);
    job = nullptr;
    work();
}

bool NaturalVoices::fetch(const juce::File& to, const std::function<void(float)>& progress, juce::String& error)
{
    to.deleteFile();
    if (!to.getParentDirectory().createDirectory()) { error = "Could not create " + to.getParentDirectory().getFullPathName(); return false; }
    if (const auto space = to.getParentDirectory().getBytesFreeOnVolume(); space > 0 && space < kArchiveBytes * 3) {
        error = "There is not enough free disk space (about 400 MB while installing).";
        return false;
    }
    juce::WebInputStream web(juce::URL(kArchiveUrl), false);
    web.withExtraHeaders("User-Agent: OHMPACKS-natural-voices").withConnectionTimeout(15000).withNumRedirectsToFollow(5);
    { const juce::ScopedLock sl(streamLock); stream = &web; }
    struct Forget {
        NaturalVoices& v;
        ~Forget() { const juce::ScopedLock sl(v.streamLock); v.stream = nullptr; }
    } forget{*this};
    if (stopping) { error = "Cancelled."; return false; }
    if (!web.connect(nullptr) || web.getStatusCode() != 200) {
        error = stopping ? juce::String("Cancelled.") : "Could not reach the download (status " + juce::String(web.getStatusCode()) + "). Is this computer online?";
        return false;
    }
    juce::FileOutputStream out(to);
    if (!out.openedOk()) { error = "Could not write " + to.getFullPathName(); return false; }
    std::vector<char> block(1 << 16);
    juce::int64 got = 0;
    int shown = -1;
    while (!stopping) {
        const int n = web.read(block.data(), static_cast<int>(block.size()));
        if (n <= 0) break;
        if (!out.write(block.data(), static_cast<size_t>(n))) { error = "Could not write the download (is the disk full?)"; return false; }
        got += n;
        if (got > kArchiveBytes) break; // not the file we expect; the check below rejects it
        if (const int percent = static_cast<int>(got * 100 / kArchiveBytes); percent != shown) { shown = percent; progress(static_cast<float>(percent) / 100.0f); }
    }
    out.flush();
    if (stopping) { error = "Cancelled."; return false; }
    if (got != kArchiveBytes) { error = "The download stopped early. Please try again."; return false; }
    return true;
}

bool NaturalVoices::downloadNow(const juce::File& target, const std::function<void(float)>& progress, juce::String& error)
{
    const auto archive = target.getSiblingFile(target.getFileName() + ".tar.bz2.partial");
    const bool ok = fetch(archive, progress, error) && install(archive, target, stopping, error);
    archive.deleteFile();
    return ok;
}

bool NaturalVoices::download(std::function<void(float)> progress, std::function<void(bool, juce::String)> done)
{
    return start([this, progress = std::move(progress), done = std::move(done), token = alive] {
        juce::String error;
        const bool ok = downloadNow(folder(), [progress, token](float f) {
            juce::MessageManager::callAsync([progress, token, f] { if (*token && progress) progress(f); });
        }, error);
        working = false;
        juce::MessageManager::callAsync([done, token, ok, error] { if (*token) done(ok, error); });
    });
}

bool NaturalVoices::speak(const std::string& text, const NaturalSpeechSettings& settings, std::function<void(float)> progress,
                          std::function<void(std::shared_ptr<ohm::AudioData>, juce::String)> done)
{
    return start([this, text, settings, progress = std::move(progress), done = std::move(done), token = alive] {
        juce::String error;
        auto audio = speakNow(folder(), text, settings, [&](float f) {
            juce::MessageManager::callAsync([progress, token, f] { if (*token && progress) progress(f); });
        }, error);
        working = false;
        juce::MessageManager::callAsync([done, token, audio, error] { if (*token) done(audio, error); });
    });
}

void NaturalVoices::unload()
{
    const juce::ScopedLock sl(modelLock);
    model = nullptr; // a job that is speaking keeps its own reference until it ends
}

bool NaturalVoices::remove()
{
    if (busy()) return false;
    unload();
    return folder().deleteRecursively();
}

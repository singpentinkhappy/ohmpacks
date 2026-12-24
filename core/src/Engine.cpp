#include "ohm/Engine.h"
#include "ohm/Takes.h"

#include "ohm/Tuning.h"

#include <algorithm>
#include <cmath>

namespace ohm {

namespace {
constexpr double kTwoPi = 6.283185307179586;
}

void panGains(double volume, double pan, float& left, float& right)
{
    const double a = (std::clamp(pan, -1.0, 1.0) + 1.0) * 0.25 * 3.141592653589793;
    left = static_cast<float>(volume * std::cos(a) * 1.4142135623730951);
    right = static_cast<float>(volume * std::sin(a) * 1.4142135623730951);
}

double noteFrequency(const Project& project, const Track& track, int degree)
{
    const int instOctave = track.instrument.rfind("sampler:", 0) == 0 ? 0 : instrumentOrDefault(track.instrument).octave;
    return projectTuning(project).frequency(degree, project.key, instOctave + track.octave);
}

std::shared_ptr<const Instrument> buildSampler(const SamplerDef& def, const AudioPool& pool)
{
    auto inst = std::make_shared<Instrument>();
    inst->id = def.instrumentId();
    inst->name = def.name;
    inst->category = "My Samplers";
    inst->description = std::to_string(def.zones.size()) + " samples";
    inst->engine = SoundEngine::Sampler;
    inst->attack = static_cast<float>(def.attack);
    inst->release = static_cast<float>(def.release);
    inst->oneShot = def.oneShot;
    inst->roundRobin = std::make_shared<std::atomic<uint32_t>>(0u);
    for (const auto& z : def.zones) {
        auto it = pool.find(z.file);
        if (it == pool.end() || !it->second || it->second->frames() == 0) continue;
        SamplerZone rz;
        rz.data = it->second;
        rz.rootHz = 440.0 * std::pow(2.0, (z.rootKey - 69.0) / 12.0);
        rz.loKey = static_cast<float>(z.loKey) - 0.5f;
        rz.hiKey = static_cast<float>(z.hiKey) + 0.5f;
        rz.loVel = z.loVel; rz.hiVel = z.hiVel;
        rz.gain = static_cast<float>(z.gain);
        inst->zones.push_back(std::move(rz));
    }
    return inst;
}

CustomInstruments buildCustomInstruments(const Project& project, const AudioPool& pool)
{
    CustomInstruments out;
    for (const auto& d : project.samplers) out[d.instrumentId()] = buildSampler(d, pool);
    return out;
}

const Instrument& trackInstrument(const Track& track, const CustomInstruments* custom)
{
    if (custom) {
        auto it = custom->find(track.instrument);
        if (it != custom->end() && it->second) return *it->second;
    }
    return instrumentOrDefault(track.instrument);
}

std::unique_ptr<Song> compileSong(const Project& p, const AudioPool& pool, const CustomInstruments* custom, FxCache* fxCache, double sampleRate)
{
    FxCache local;
    FxCache& cache = fxCache ? *fxCache : local;
    cache.sampleRate = sampleRate; // a new rate rebuilds the chains (the rate is in their signature)
    cache.pool = &pool;            // user impulse responses
    std::vector<std::pair<std::string, std::shared_ptr<FxChain>>> keep; // chains of tracks that still exist
    auto song = std::make_unique<Song>();
    song->bpm = std::clamp(p.bpm, 20.0, 400.0);
    song->length = p.lengthInBeats();
    song->loop = p.loop && p.loopEnd > p.loopStart + 0.01;
    song->loopStart = p.loopStart;
    song->loopEnd = p.loopEnd;
    song->master = static_cast<float>(p.masterVolume);
    if (custom) for (const auto& [id, inst] : *custom) song->instruments.push_back(inst);

    // Modulators, in order; effect routes refer to them by index.
    std::vector<std::string> modIds;
    for (const Modulator& m : p.modulators) {
        if (static_cast<int>(song->mods.size()) >= kMaxModulators) break;
        SongModulator sm;
        sm.kind = m.kind;
        sm.shape = m.shape;
        sm.rate = std::clamp(m.rate, 0.01, 40.0);
        sm.syncBeats = lfoSyncBeats(m.sync);
        sm.source = p.indexOf(m.source);
        if (sm.source >= Engine::kMaxTracks) sm.source = -1;
        sm.attack = m.attack; sm.release = m.release; sm.floor = std::min(-6.0, m.floor);
        song->mods.push_back(sm);
        modIds.push_back(m.id);
    }
    if (!p.masterEffects.empty()) {
        song->masterFx = cache.chainFor("__master__", p.masterEffects, song->bpm, modIds);
        keep.emplace_back("__master__", song->masterFx);
    }

    const bool anySolo = std::any_of(p.tracks.begin(), p.tracks.end(), [](const Track& t) { return t.solo; });
    const size_t count = std::min<size_t>(p.tracks.size(), Engine::kMaxTracks);
    song->tracks.resize(count);
    for (size_t i = 0; i < count; ++i) {
        const Track& t = p.tracks[i];
        SongTrack& st = song->tracks[i];
        st.instrument = &trackInstrument(t, custom);
        const bool audible = !t.mute && (!anySolo || t.solo);
        panGains(audible ? t.volume : 0.0, t.pan, st.gainL, st.gainR);
        st.reverbSend = static_cast<float>(std::clamp(t.reverbSend, 0.0, 1.0));
        if (!t.effects.empty()) {
            st.fx = cache.chainFor(t.id, t.effects, song->bpm, modIds);
            keep.emplace_back(t.id, st.fx);
        }
        if (t.kind == Track::Kind::Instrument) {
            st.notes.reserve(t.notes.size());
            std::vector<const Note*> order;
            for (const Note& n : t.notes) order.push_back(&n);
            std::stable_sort(order.begin(), order.end(), [](const Note* a, const Note* b) { return a->start < b->start; });
            const bool sung = st.instrument->engine == SoundEngine::Voice;
            const SongNote* prev = nullptr;
            for (const Note* n : order) {
                SongNote sn;
                sn.start = n->start; sn.end = n->end();
                sn.frequency = noteFrequency(p, t, n->degree);
                sn.velocity = static_cast<float>(n->velocity);
                sn.row = n->degree;
                if (sung) {
                    sn.syllable = phonemize(n->lyric);
                    sn.upperFrequency = noteFrequency(p, t, n->degree + 1);
                    // Legato: the note right before (touching or overlapping) is glided from.
                    if (prev && n->start - prev->end <= 0.26) sn.prevFrequency = prev->frequency;
                    if (sn.syllable.melisma && prev) { // hold the previous vowel
                        for (int k = 0; k < prev->syllable.count; ++k)
                            if (isVowel(prev->syllable.ph[static_cast<size_t>(k)])) { sn.syllable.ph[0] = prev->syllable.ph[static_cast<size_t>(k)]; sn.syllable.count = 1; break; }
                        if (sn.syllable.count == 0) { sn.syllable.ph[0] = Ph::A; sn.syllable.count = 1; }
                    }
                }
                st.notes.push_back(sn);
                prev = &st.notes.back();
            }
        }
        for (const AudioClip& c : t.clips)
            for (const CompPlay& play : compPlays(c, p.bpm)) {
                auto it = pool.find(play.file(c));
                if (it == pool.end() || !it->second) continue;
                st.clips.push_back({c.start + play.from, c.start + play.to, play.offsetSeconds, static_cast<float>(c.gain), it->second,
                                    play.fadeIn, play.fadeOut, c.start, c.start + c.length, c.fadeIn, c.fadeOut});
            }
    }
    cache.chains = std::move(keep);
    return song;
}

Engine::Engine() = default;

void AudioPreview::play(std::shared_ptr<const AudioData> audio)
{
    const bool any = audio != nullptr && audio->frames() > 0;
    if (++next_ >= kEnded) next_ = 1;
    asked_ = any ? next_ : 0;
    playing_.store(any ? next_ : kEnded, std::memory_order_release);
    auto s = std::make_unique<Sound>();
    s->audio = any ? std::move(audio) : nullptr;
    s->id = next_;
    sounds_.publish(std::move(s));
}

void AudioPreview::process(float* left, float* right, int n, double sampleRate) noexcept
{
    const Sound* s = sounds_.acquire();
    if (s == nullptr || s->audio == nullptr || sampleRate <= 0) return;
    if (s->id != current_) { current_ = s->id; at_ = 0; }
    const auto& l = s->audio->left;
    const auto& r = s->audio->right.empty() ? l : s->audio->right;
    const double step = s->audio->sampleRate / sampleRate;
    for (int i = 0; i < n; ++i, at_ += step) {
        const auto k = static_cast<size_t>(at_);
        if (k + 1 >= l.size()) {
            uint32_t mine = current_; // unless a newer sound was asked for meanwhile
            playing_.compare_exchange_strong(mine, kEnded, std::memory_order_acq_rel);
            return;
        }
        const auto f = static_cast<float>(at_ - static_cast<double>(k));
        const float a = l[k] + f * (l[k + 1] - l[k]), b = r[k] + f * (r[k + 1] - r[k]);
        if (left == right) left[i] += 0.5f * (a + b);
        else { left[i] += a; right[i] += b; }
    }
}

void Engine::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr_ = sampleRate > 0 ? sampleRate : 48000.0;
    for (auto& v : voices_) v.prepare(sr_);
    for (size_t i = 0; i < static_cast<size_t>(kMaxTracks); ++i) {
        gainL_[i].prepare(sr_, 15.0);
        gainR_[i].prepare(sr_, 15.0);
        meters_[i].prepare(sr_);
    }
    master_.prepare(sr_, 15.0);
    masterMeter_.prepare(sr_);
    loudness_.prepare(sr_);
    modPhase_.fill(0.0); modHeld_.fill(0.0f); modNext_.fill(0.0f); modValue_.fill(0.0f); trackPeak_.fill(0.0f);
    clickCoeff_ = std::exp(-1.0f / static_cast<float>(0.012 * sr_));
    sendReverb_ = makeSendReverb(sr_);
    lastSong_ = nullptr;
}

void Engine::setPosition(double beats) noexcept
{
    Event e;
    e.type = Event::Type::Seek;
    e.value = std::max(-16.0, beats); // negative = count-in before the song start
    events_.push(e);
    position_.store(e.value);
}

void Engine::setRecording(bool on, double fromBeat) noexcept
{
    if (on) { recordStart_.store(kNotRecorded); recordFrom_.store(fromBeat); ring_.resetDropped(); }
    recording_.store(on);
}

bool Engine::noteOn(int track, const Instrument* instrument, double frequency, float velocity, int row, uint32_t tag)
{
    Event e;
    e.type = Event::Type::NoteOn;
    e.track = track; e.instrument = instrument; e.value = frequency; e.velocity = velocity; e.row = row; e.tag = tag;
    return events_.push(e);
}

bool Engine::noteOff(uint32_t tag)
{
    Event e;
    e.type = Event::Type::NoteOff;
    e.tag = tag;
    return events_.push(e);
}

void Engine::allNotesOff()
{
    Event e;
    e.type = Event::Type::AllOff;
    events_.push(e);
}

void Engine::startVoice(const VoiceStart& vs) noexcept
{
    Voice* best = nullptr;
    for (auto& v : voices_)
        if (!v.active()) { best = &v; break; }
    if (!best) { // steal: oldest releasing voice, else oldest voice
        for (auto& v : voices_)
            if (v.releasing() && (!best || v.startOrder() < best->startOrder())) best = &v;
        if (!best)
            for (auto& v : voices_)
                if (!best || v.startOrder() < best->startOrder()) best = &v;
    }
    best->start(vs);
    best->setStartOrder(++voiceCounter_);
}

void Engine::resetCursors(const Song& song) noexcept
{
    for (size_t t = 0; t < song.tracks.size() && t < cursor_.size(); ++t) {
        const auto& notes = song.tracks[t].notes;
        cursor_[t] = static_cast<size_t>(std::lower_bound(notes.begin(), notes.end(), pos_ - 1e-9,
                         [](const SongNote& n, double b) { return n.start < b; }) - notes.begin());
    }
}

void Engine::process(float* left, float* right, int n, const float* input) noexcept
{
    if (input && tuner_.load(std::memory_order_relaxed)) tunerRing_.write(input, static_cast<size_t>(n));
    const Song* song = songs_.acquire();
    bool reset = song != lastSong_;
    lastSong_ = song;

    Event e;
    while (events_.pop(e)) {
        switch (e.type) {
            case Event::Type::NoteOn: {
                VoiceStart vs;
                vs.instrument = e.instrument; vs.frequency = e.value; vs.velocity = e.velocity;
                vs.row = e.row; vs.track = e.track; vs.tag = e.tag; vs.gateSamples = -1;
                if (vs.instrument) startVoice(vs);
                break;
            }
            case Event::Type::NoteOff:
                for (auto& v : voices_) if (v.active() && v.tag() == e.tag) v.release();
                break;
            case Event::Type::AllOff:
                for (auto& v : voices_) v.release();
                break;
            case Event::Type::Seek:
                pos_ = e.value;
                reset = true;
                for (auto& v : voices_) if (v.tag() == 0) v.release();
                break;
        }
    }

    const bool playing = playing_.load(std::memory_order_relaxed) && song != nullptr;
    if (!playing && wasPlaying_)
        for (auto& v : voices_) if (v.tag() == 0) v.release(); // sequenced notes stop with the transport
    if (playing && !wasPlaying_) reset = true;
    wasPlaying_ = playing;
    if (reset && song) resetCursors(*song);

    const bool rec = recording_.load(std::memory_order_relaxed);
    if (!rec) wasRecording_ = false;

    for (int done = 0; done < n;) {
        int c = std::min(kChunk, n - done);
        if (playing && song->loop && pos_ < song->loopEnd) { // stop the chunk exactly at the loop end
            const double spS = sr_ * 60.0 / song->bpm;
            const int toEnd = static_cast<int>(std::ceil((song->loopEnd - pos_) * spS));
            c = std::clamp(toEnd, 1, c);
        }
        renderChunk(song, done, c, playing, input, left, right);
        done += c;
    }
    position_.store(pos_, std::memory_order_relaxed);
    for (auto& m : meters_) m.publish();
    masterMeter_.publish();
}

void Engine::renderChunk(const Song* song, int offset, int n, bool playing, const float* input, float* left, float* right) noexcept
{
    const size_t numTracks = song ? std::min<size_t>(song->tracks.size(), kMaxTracks) : 0;
    for (size_t t = 0; t < numTracks; ++t) {
        std::fill_n(busMono_[t].begin(), n, 0.0f);
        std::fill_n(busL_[t].begin(), n, 0.0f);
        std::fill_n(busR_[t].begin(), n, 0.0f);
    }
    float* outL = left + offset;
    float* outR = right + offset;
    std::fill_n(outL, n, 0.0f);
    std::fill_n(outR, n, 0.0f);

    if (playing) {
        const double spb = 60.0 / song->bpm;
        const double spS = sr_ * spb; // samples per beat
        const double b0 = pos_, b1 = pos_ + n / spS;

        // Sequencer: start notes that begin in this chunk.
        for (size_t t = 0; t < numTracks; ++t) {
            const SongTrack& st = song->tracks[t];
            size_t& cur = cursor_[t];
            while (cur < st.notes.size() && st.notes[cur].start < b1) {
                const SongNote& sn = st.notes[cur++];
                if (sn.start < b0 - 1e-9) continue;
                VoiceStart vs;
                vs.instrument = st.instrument; vs.frequency = sn.frequency; vs.velocity = sn.velocity; vs.row = sn.row;
                vs.syllable = sn.syllable; vs.prevFrequency = sn.prevFrequency; vs.upperFrequency = sn.upperFrequency;
                vs.gateSamples = static_cast<int64_t>((sn.end - sn.start) * spS);
                vs.track = static_cast<int>(t);
                vs.tag = 0;
                startVoice(vs);
            }
            // Audio clips.
            for (const SongClip& clip : st.clips) {
                if (clip.end <= b0 || clip.start >= b1 || !clip.data) continue;
                const AudioData& d = *clip.data;
                const size_t frames = d.frames();
                const bool stereo = d.right.size() == frames;
                for (int i = 0; i < n; ++i) {
                    const double beat = b0 + i / spS;
                    if (beat < clip.start || beat >= clip.end) continue;
                    const double src = (clip.offsetSeconds + (beat - clip.start) * spb) * d.sampleRate;
                    if (src < 0) continue;
                    const size_t i0 = static_cast<size_t>(src);
                    if (i0 + 1 >= frames) continue;
                    float g = clip.gain;
                    if (clip.fadeIn > 0 && beat < clip.start + clip.fadeIn)
                        g *= static_cast<float>(std::sin(1.5707963267948966 * (beat - clip.start) / clip.fadeIn));
                    if (clip.fadeOut > 0 && beat > clip.end - clip.fadeOut)
                        g *= static_cast<float>(std::cos(1.5707963267948966 * std::min(1.0, (beat - (clip.end - clip.fadeOut)) / clip.fadeOut)));
                    if (clip.clipFadeIn > 0 && beat < clip.clipStart + clip.clipFadeIn)
                        g *= static_cast<float>(std::sin(1.5707963267948966 * std::max(0.0, (beat - clip.clipStart) / clip.clipFadeIn)));
                    if (clip.clipFadeOut > 0 && beat > clip.clipEnd - clip.clipFadeOut)
                        g *= static_cast<float>(std::cos(1.5707963267948966 * std::min(1.0, (beat - (clip.clipEnd - clip.clipFadeOut)) / clip.clipFadeOut)));
                    const float fr = static_cast<float>(src - static_cast<double>(i0));
                    const float l = d.left[i0] + fr * (d.left[i0 + 1] - d.left[i0]);
                    const float r = stereo ? d.right[i0] + fr * (d.right[i0 + 1] - d.right[i0]) : l;
                    busL_[t][static_cast<size_t>(i)] += l * g;
                    busR_[t][static_cast<size_t>(i)] += r * g;
                }
            }
        }

        // Metronome: a click on every beat, accent on the bar.
        if (metronome_.load(std::memory_order_relaxed) || b0 < -1e-9) { // always click during a count-in
            const double nextBeat = std::ceil(b0 - 1e-9);
            if (nextBeat < b1) {
                clickEnv_ = 0.35f;
                clickHz_ = (static_cast<long long>(nextBeat) % 4 == 0) ? 1600.0 : 1000.0;
                clickPhase_ = 0;
            }
        }

        // Recording tap.
        if (recording_.load(std::memory_order_relaxed) && input && b0 >= recordFrom_.load(std::memory_order_relaxed) - 1e-9) {
            if (!wasRecording_) { recordStart_.store(b0); wasRecording_ = true; }
            ring_.write(input + offset, static_cast<size_t>(n));
        }

        pos_ = b1;
        if (song->loop && pos_ >= song->loopEnd - 1e-9) {
            pos_ = song->loopStart + std::max(0.0, pos_ - song->loopEnd);
            if (!recording_.load(std::memory_order_relaxed)) resetCursors(*song);
            for (auto& v : voices_) if (v.tag() == 0) v.release();
        } else if (!song->loop && pos_ >= song->length && !recording_.load(std::memory_order_relaxed)) {
            playing_.store(false); // end of song
        }
    }

    // Voices into their track bus (live voices on a missing track go to master).
    std::array<float, kChunk> orphan{};
    for (auto& v : voices_) {
        if (!v.active()) continue;
        const size_t t = static_cast<size_t>(v.track());
        v.render(t < numTracks ? busMono_[t].data() : orphan.data(), n);
    }

    // Modulators for this chunk.
    const int modCount = song ? static_cast<int>(std::min<size_t>(song->mods.size(), kMaxModulators)) : 0;
    if (song) runModulators(*song, n, playing);

    // Mix: insert effects, fader and pan, then the reverb send.
    std::array<float, kChunk> revL{}, revR{}, tl{}, tr{};
    bool anySend = false;
    for (size_t t = 0; t < numTracks; ++t) {
        const SongTrack& st = song->tracks[t];
        gainL_[t].setTarget(st.gainL);
        gainR_[t].setTarget(st.gainR);
        for (int i = 0; i < n; ++i) {
            const size_t k = static_cast<size_t>(i);
            tl[k] = busMono_[t][k] + busL_[t][k];
            tr[k] = busMono_[t][k] + busR_[t][k];
        }
        if (st.fx) {
            st.fx->modulate(modValue_.data(), modCount);
            st.fx->process(tl.data(), tr.data(), n);
        }
        float peak = 0;
        for (int i = 0; i < n; ++i) peak = std::max(peak, std::max(std::fabs(tl[static_cast<size_t>(i)]), std::fabs(tr[static_cast<size_t>(i)])));
        trackPeak_[t] = peak;
        const float send = st.reverbSend;
        anySend = anySend || send > 0.0f;
        for (int i = 0; i < n; ++i) {
            const size_t k = static_cast<size_t>(i);
            const float gl = gainL_[t].next(), gr = gainR_[t].next();
            const float l = tl[k] * gl;
            const float r = tr[k] * gr;
            meters_[t].push(std::max(std::fabs(l), std::fabs(r)));
            outL[i] += l;
            outR[i] += r;
            revL[k] += l * send;
            revR[k] += r * send;
        }
    }
    if (sendReverb_ && (anySend || revTail_ > 0)) {
        sendReverb_->process(revL.data(), revR.data(), n);
        float peak = 0;
        for (int i = 0; i < n; ++i) {
            outL[i] += revL[static_cast<size_t>(i)];
            outR[i] += revR[static_cast<size_t>(i)];
            peak = std::max(peak, std::fabs(revL[static_cast<size_t>(i)]) + std::fabs(revR[static_cast<size_t>(i)]));
        }
        // Keep the reverb running until its tail has died away.
        revTail_ = anySend ? static_cast<int>(sr_ * 10) : (peak > 1e-6f ? revTail_ - n : 0);
    }
    for (int i = 0; i < n; ++i) { // live notes on a missing track join before the master chain
        outL[i] += orphan[static_cast<size_t>(i)];
        outR[i] += orphan[static_cast<size_t>(i)];
    }
    if (song && song->masterFx) {
        song->masterFx->modulate(modValue_.data(), modCount);
        song->masterFx->process(outL, outR, n);
    }
    master_.setTarget(song ? song->master : 0.8f);
    for (int i = 0; i < n; ++i) {
        float click = 0;
        if (clickEnv_ > 1e-4f) {
            click = clickEnv_ * static_cast<float>(std::sin(kTwoPi * clickPhase_));
            clickPhase_ += clickHz_ / sr_;
            clickEnv_ *= clickCoeff_;
        }
        const float g = master_.next();
        auto soft = [](float x) { // gentle safety clip above -1 dBFS
            const float a = std::fabs(x);
            if (a <= 0.89f) return x;
            const float y = 0.89f + 0.11f * std::tanh((a - 0.89f) / 0.11f);
            return x < 0 ? -y : y;
        };
        const float ml = outL[i] * g, mr = outR[i] * g;
        loudness_.push(ml, mr); // the song's loudness, without the metronome
        outL[i] = soft(ml + click);
        outR[i] = soft(mr + click);
        masterMeter_.push(std::max(std::fabs(outL[i]), std::fabs(outR[i])));
    }
}

void Engine::runModulators(const Song& song, int n, bool playing) noexcept
{
    const size_t count = std::min<size_t>(song.mods.size(), kMaxModulators);
    auto random = [this] { rng_ = rng_ * 1664525u + 1013904223u; return static_cast<float>(rng_ >> 8) / 8388608.0f - 1.0f; };
    for (size_t i = 0; i < count; ++i) {
        const SongModulator& m = song.mods[i];
        float v = 0.0f;
        if (m.kind == Modulator::Kind::Lfo) {
            const double before = modPhase_[i];
            if (m.syncBeats > 0 && playing) {
                modPhase_[i] = pos_ / m.syncBeats; // locked to the song position
            } else {
                const double hz = m.syncBeats > 0 ? song.bpm / 60.0 / m.syncBeats : m.rate;
                modPhase_[i] += hz * n / sr_;
            }
            if (std::floor(modPhase_[i]) != std::floor(before)) { modHeld_[i] = modNext_[i]; modNext_[i] = random(); }
            if (modPhase_[i] > 1e6 || modPhase_[i] < -1e6) modPhase_[i] -= std::floor(modPhase_[i]);
            v = lfoShape(m.shape, modPhase_[i], modHeld_[i], modNext_[i]);
        } else {
            const float peak = m.source >= 0 && m.source < kMaxTracks ? trackPeak_[static_cast<size_t>(m.source)] : 0.0f;
            const float db = peak > 1e-9f ? 20.0f * std::log10(peak) : -200.0f;
            const float target = std::clamp(static_cast<float>((db - m.floor) / -m.floor), 0.0f, 1.0f);
            const double ms = target > modValue_[i] ? m.attack : m.release;
            const float c = static_cast<float>(std::exp(-static_cast<double>(n) / (std::max(0.1, ms) * 0.001 * sr_)));
            v = target + c * (modValue_[i] - target);
        }
        modValue_[i] = v;
        modOut_[i].store(v, std::memory_order_relaxed);
    }
    for (size_t i = count; i < static_cast<size_t>(kMaxModulators); ++i) { modValue_[i] = 0.0f; modOut_[i].store(0.0f, std::memory_order_relaxed); }
}

void Engine::renderOffline(std::unique_ptr<Song> song, double sampleRate, double seconds,
                           std::vector<float>& left, std::vector<float>& right)
{
    auto engine = std::make_unique<Engine>();
    engine->prepare(sampleRate, 512);
    engine->setSong(std::move(song));
    engine->setPosition(0.0);
    engine->play();
    const size_t total = static_cast<size_t>(std::max(0.0, seconds) * sampleRate);
    left.assign(total, 0.0f);
    right.assign(total, 0.0f);
    for (size_t done = 0; done < total;) {
        const int n = static_cast<int>(std::min<size_t>(512, total - done));
        engine->playing_.store(true); // keep the tail rendering after the song end
        engine->process(left.data() + done, right.data() + done, n, nullptr);
        done += static_cast<size_t>(n);
    }
}

} // namespace ohm

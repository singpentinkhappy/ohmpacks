// AI Composer: a rule-based arranger. See Composer.h.

#include "ohm/Composer.h"

#include "ohm/Effects.h"
#include "ohm/Ensemble.h"
#include "ohm/Instruments.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <random>

namespace ohm {

namespace {

// ------------------------------------------------------------------ tables

struct PartDef {
    const char* role;
    const char* instrument;
    const char* name;
    double volume, pan;
    const char* color;
    const char* fx = nullptr; // effect presets for the track, "A+B" chains two
};

struct SectionDef { const char* name; int bars; double energy; };

struct GenreDef {
    ComposerGenre info;
    double swing;
    std::vector<PartDef> parts;
    std::vector<SectionDef> form;
};

const char* kRed = "#ef4b4f";
const char* kBlue = "#4fa3ff";
const char* kGreen = "#3fd68c";
const char* kBrass = "#d9a944";
const char* kPurple = "#a77bf3";
const char* kTeal = "#3aa6a0";
const char* kOrange = "#e0773a";
const char* kPink = "#e46aa8";

const std::vector<SectionDef> kSongForm{{"Intro", 4, 0.4}, {"Verse", 8, 0.6}, {"Chorus", 8, 1.0}, {"Verse", 8, 0.6},
                                        {"Chorus", 8, 1.0}, {"Bridge", 4, 0.5}, {"Chorus", 8, 1.0}, {"Outro", 4, 0.35}};

const std::vector<GenreDef>& genres()
{
    static const std::vector<GenreDef> g = [] {
        std::vector<GenreDef> v;
        v.push_back({{"pop", "Pop", "Drums, bass, piano, guitar, pad and a lead melody", 108, "major", "minor", 52}, 0.0,
                     {{"drums", "drums", "Drums", 0.8, 0, kRed}, {"bass", "bass", "Bass", 0.75, 0, kBlue},
                      {"keys", "piano", "Piano", 0.6, -0.15, kBrass}, {"guitar", "aguitar", "Acoustic Guitar", 0.55, 0.3, kOrange},
                      {"pad", "pad", "Pad", 0.4, 0, kPurple}, {"lead", "lead", "Lead", 0.6, 0.05, kGreen}},
                     kSongForm});
        v.push_back({{"rock", "Rock", "Driving drums, bass, distorted guitars and organ", 124, "major", "minor", 52}, 0.0,
                     {{"drums", "drums", "Drums", 0.85, 0, kRed}, {"bass", "bass", "Bass", 0.75, 0, kBlue},
                      {"guitar", "eguitar", "Rhythm Guitar", 0.6, -0.35, kOrange}, {"keys", "organ", "Organ", 0.4, 0.3, kBrass},
                      {"lead", "lead", "Lead", 0.6, 0.1, kGreen}},
                     kSongForm});
        v.push_back({{"ballad", "Ballad", "Slow and emotional: soft drums, piano arpeggios and strings", 72, "major", "minor", 44}, 0.0,
                     {{"drums", "drums", "Drums", 0.6, 0, kRed}, {"bass", "bass", "Bass", 0.65, 0, kBlue},
                      {"keys", "piano", "Piano", 0.7, -0.1, kBrass}, {"pad", "analog-strings", "Strings", 0.45, 0.15, kPurple},
                      {"lead", "lead", "Lead", 0.55, 0, kGreen}},
                     {{"Intro", 4, 0.3}, {"Verse", 8, 0.5}, {"Chorus", 8, 0.85}, {"Verse", 8, 0.55}, {"Chorus", 8, 0.9}, {"Outro", 8, 0.35}}});
        v.push_back({{"edm", "EDM", "Four on the floor, offbeat bass, plucks, pads and a big lead", 126, "minor", "minor", 64}, 0.0,
                     {{"drums", "drums", "Drums", 0.85, 0, kRed}, {"bass", "analog-bass", "Bass", 0.75, 0, kBlue},
                      {"pad", "wt-pad", "Pad", 0.45, 0, kPurple}, {"pluck", "wt-pluck", "Pluck", 0.5, -0.2, kTeal},
                      {"lead", "analog-lead", "Lead", 0.55, 0.1, kGreen}},
                     {{"Intro", 8, 0.4}, {"Build", 8, 0.7}, {"Drop", 16, 1.0}, {"Break", 8, 0.3}, {"Build", 8, 0.75}, {"Drop", 16, 1.0}}});
        v.push_back({{"lofi", "Lo-fi Hip Hop", "Swung, dusty beat with electric piano seventh chords", 82, "dorian", "minor", 32}, 0.55,
                     {{"drums", "drums", "Drums", 0.7, 0, kRed}, {"bass", "bass", "Bass", 0.7, 0, kBlue},
                      {"keys", "epiano", "Electric Piano", 0.6, -0.1, kBrass}, {"lead", "fm-bell", "Bell", 0.4, 0.2, kGreen},
                      {"pad", "wt-pad", "Pad", 0.25, 0, kPurple}},
                     {{"Intro", 4, 0.4}, {"Verse", 8, 0.65}, {"Chorus", 8, 0.8}, {"Verse", 8, 0.65}, {"Outro", 4, 0.4}}});
        v.push_back({{"funk", "Funk", "Sixteenth-note groove, slap bass, scratchy guitar and brass stabs", 104, "dorian", "minor", 40}, 0.15,
                     {{"drums", "drums", "Drums", 0.8, 0, kRed}, {"bass", "fm-bass", "Bass", 0.8, 0, kBlue},
                      {"guitar", "eguitar", "Guitar", 0.5, -0.35, kOrange}, {"keys", "organ", "Organ", 0.45, 0.3, kBrass},
                      {"brass", "analog-brass", "Brass", 0.5, 0.15, kPink}},
                     {{"Intro", 4, 0.5}, {"Verse", 8, 0.7}, {"Chorus", 8, 1.0}, {"Verse", 8, 0.7}, {"Chorus", 8, 1.0}, {"Outro", 4, 0.5}}});
        v.push_back({{"dangdut", "Dangdut Koplo", "Kendang koplo groove, bass, keyboard, guitar and suling", 140, "harmonic", "harmonic", 48}, 0.0,
                     {{"perc", "kendang", "Kendang", 0.85, 0, kRed}, {"bass", "bass", "Bass", 0.75, 0, kBlue},
                      {"keys", "organ", "Keyboard", 0.45, 0.25, kBrass}, {"guitar", "aguitar", "Guitar", 0.5, -0.3, kOrange},
                      {"pad", "analog-strings", "Strings", 0.3, 0, kPurple}, {"lead", "suling", "Suling", 0.65, 0.05, kGreen}},
                     {{"Intro", 4, 0.6}, {"Verse", 8, 0.6}, {"Chorus", 8, 1.0}, {"Interlude", 4, 0.8}, {"Verse", 8, 0.6},
                      {"Chorus", 8, 1.0}, {"Outro", 4, 0.5}}});
        v.push_back({{"gamelan_jawa", "Gamelan Jawa (Lancaran)", "Balungan with peking, bonang, kendang, suling and kenong, kempul, gong", 84,
                      "pelog", "slendro", 30}, 0.0,
                     {{"balungan", "saron", "Saron (Balungan)", 0.7, 0, kBrass}, {"ens:Peking", "peking", "Peking", 0.5, 0.25, kOrange},
                      {"ens:Bonang", "bonang", "Bonang", 0.55, -0.25, kTeal}, {"ens:Colotomy", "gong", "Colotomy", 0.7, 0, kPurple},
                      {"perc", "kendang", "Kendang", 0.75, 0, kRed}, {"lead", "suling", "Suling", 0.5, 0.1, kGreen}},
                     {{"Buka", 2, 0.4}, {"Gongan A", 8, 0.7}, {"Gongan B", 8, 0.9}, {"Gongan A", 8, 0.8}, {"Suwuk", 4, 0.4}}});
        v.push_back({{"gamelan_bali", "Gamelan Bali (Kotekan)", "Fast interlocking kotekan over a jegog melody and gong", 128, "selisir",
                      "selisir", 32}, 0.0,
                     {{"balungan", "jegog", "Jegog (Melody)", 0.7, 0, kBrass}, {"ens:Kotekan", "gender", "Kotekan", 0.5, 0, kOrange},
                      {"ens:Colotomy", "gong", "Colotomy", 0.7, 0, kPurple}, {"perc", "kendang", "Kendang", 0.75, 0, kRed}},
                     {{"Pengawit", 4, 0.5}, {"Pengecet", 8, 0.8}, {"Angsel", 4, 1.0}, {"Pengecet", 8, 0.9}, {"Pekaad", 8, 0.6}}});
        v.push_back({{"degung", "Degung (Sunda)", "Sundanese degung: saron, bonang, kacapi, suling, kendang and gong", 88, "degung", "degung", 32}, 0.0,
                     {{"balungan", "saron", "Saron", 0.65, 0, kBrass}, {"ens:Bonang", "bonang", "Bonang", 0.5, -0.25, kTeal},
                      {"ens:Colotomy", "gong", "Jengglong and Gong", 0.65, 0, kPurple}, {"pluck", "kacapi", "Kacapi", 0.5, 0.3, kOrange},
                      {"perc", "kendang", "Kendang", 0.7, 0, kRed}, {"lead", "suling", "Suling", 0.6, 0.05, kGreen}},
                     {{"Pangkat", 4, 0.4}, {"Lagu A", 8, 0.7}, {"Lagu B", 8, 0.85}, {"Lagu A", 8, 0.75}, {"Panutup", 4, 0.4}}});
        v.push_back({{"raga", "Indian Raga", "Drone, sitar and bansuri over tabla in teental: alap, jor, gat, jhala", 90, "yaman", "bhairav", 40}, 0.0,
                     {{"drone", "pad", "Drone", 0.35, 0, kPurple}, {"perc", "tabla", "Tabla", 0.8, 0, kRed},
                      {"lead", "sitar", "Sitar", 0.7, -0.1, kGreen}, {"lead2", "bansuri", "Bansuri", 0.45, 0.2, kTeal}},
                     {{"Alap", 8, 0.25}, {"Jor", 8, 0.5}, {"Gat", 16, 0.8}, {"Jhala", 8, 1.0}}});
        v.push_back({{"maqam", "Arabic Maqam", "Oud and qanun over darbuka maqsum, with ney", 100, "rast", "hijaz", 36}, 0.0,
                     {{"perc", "darbuka", "Darbuka", 0.8, 0, kRed}, {"bass", "bass", "Bass", 0.55, 0, kBlue},
                      {"lead", "oud", "Oud", 0.7, -0.15, kGreen}, {"lead2", "qanun", "Qanun", 0.5, 0.25, kTeal},
                      {"pad", "ney", "Ney", 0.4, 0.05, kPurple}},
                     {{"Taqsim", 4, 0.3}, {"Theme A", 8, 0.7}, {"Theme B", 8, 0.9}, {"Theme A", 8, 0.8}, {"Qafla", 8, 0.5}}});
        v.push_back({{"ambient", "Ambient", "Slow pads, kalimba and handpan with singing bowls", 70, "major", "minor", 40}, 0.0,
                     {{"pad", "wt-pad", "Pad", 0.5, 0, kPurple}, {"pluck", "kalimba", "Kalimba", 0.45, -0.25, kTeal},
                      {"lead", "handpan", "Handpan", 0.5, 0.2, kGreen}, {"fx", "bowl", "Singing Bowl", 0.35, 0, kBrass}},
                     {{"Opening", 8, 0.3}, {"Drift", 16, 0.55}, {"Swell", 8, 0.8}, {"Fade", 8, 0.3}}});
        // ---- rock and guitar music
        const std::vector<SectionDef> metalForm{{"Intro", 4, 0.7}, {"Verse", 8, 0.8}, {"Chorus", 8, 1.0}, {"Verse", 8, 0.8}, {"Chorus", 8, 1.0},
                                                {"Breakdown", 4, 0.9}, {"Solo", 8, 1.0}, {"Chorus", 8, 1.0}, {"Outro", 4, 0.6}};
        v.push_back({{"metal", "Metal", "Double kick, palm-muted riffs on two guitars, a lead and a breakdown", 150, "minor", "harmonic", 60}, 0.0,
                     {{"drums", "drums", "Drums", 0.85, 0, kRed}, {"bass", "bass", "Bass", 0.75, 0, kBlue},
                      {"guitar", "eguitar", "Rhythm Guitar L", 0.6, -0.6, kOrange, "Modern Metal"},
                      {"guitar2", "eguitar", "Rhythm Guitar R", 0.6, 0.6, kOrange, "Modern Metal"},
                      {"lead", "eguitar", "Lead Guitar", 0.6, 0.05, kGreen, "High Gain Lead"}},
                     metalForm});
        v.push_back({{"punk", "Punk Rock", "Fast eighth-note power chords, skate beat and a shouted-style melody", 176, "major", "minor", 44}, 0.0,
                     {{"drums", "drums", "Drums", 0.85, 0, kRed}, {"bass", "bass", "Bass", 0.75, 0, kBlue},
                      {"guitar", "eguitar", "Guitar", 0.62, -0.4, kOrange, "Crunch Rhythm"},
                      {"guitar2", "eguitar", "Guitar 2", 0.55, 0.4, kOrange, "Fuzz Solo"},
                      {"lead", "lead", "Lead", 0.55, 0.05, kGreen}},
                     kSongForm});
        v.push_back({{"alternative", "Alternative Rock", "Clean arpeggios in the verse, loud power chords in the chorus", 116, "major", "minor", 52}, 0.0,
                     {{"drums", "drums", "Drums", 0.8, 0, kRed}, {"bass", "bass", "Bass", 0.72, 0, kBlue},
                      {"guitar", "eguitar", "Guitar", 0.58, -0.35, kOrange, "Crunch Rhythm"},
                      {"pluck", "eguitar", "Clean Guitar", 0.45, 0.35, kTeal, "Clean Chorus"},
                      {"pad", "wt-pad", "Pad", 0.3, 0, kPurple}, {"lead", "lead", "Lead", 0.55, 0.05, kGreen}},
                     kSongForm});
        v.push_back({{"shoegaze", "Shoegaze", "A wall of fuzzed, reverb-drenched guitars, washy cymbals and a dreamy melody", 92, "major", "minor", 44}, 0.0,
                     {{"drums", "drums", "Drums", 0.7, 0, kRed}, {"bass", "bass", "Bass", 0.7, 0, kBlue},
                      {"guitar", "eguitar", "Wall of Guitars", 0.55, -0.5, kOrange, "Fuzz Solo+Ambient Wash"},
                      {"guitar2", "eguitar", "Wall of Guitars 2", 0.5, 0.5, kOrange, "Fuzz Solo+Ambient Wash"},
                      {"pad", "wt-pad", "Pad", 0.4, 0, kPurple}, {"lead", "wt-lead", "Dream Lead", 0.45, 0.05, kGreen, "Ambient Wash"}},
                     {{"Intro", 4, 0.5}, {"Verse", 8, 0.6}, {"Chorus", 8, 1.0}, {"Verse", 8, 0.65}, {"Chorus", 8, 1.0}, {"Outro", 8, 0.75}}});
        v.push_back({{"mathrock", "Math Rock", "Tapped guitar arpeggios over displaced, odd-grouped drums", 140, "major", "minor", 44}, 0.0,
                     {{"drums", "drums", "Drums", 0.8, 0, kRed}, {"bass", "bass", "Bass", 0.72, 0, kBlue},
                      {"tap", "eguitar", "Tapped Guitar", 0.55, -0.3, kTeal, "Clean Chorus"},
                      {"guitar", "eguitar", "Rhythm Guitar", 0.5, 0.4, kOrange, "Crunch Rhythm"}},
                     {{"Intro", 4, 0.6}, {"Part A", 8, 0.8}, {"Part B", 8, 0.9}, {"Part A", 8, 0.8}, {"Breakdown", 4, 0.5},
                      {"Part C", 8, 1.0}, {"Outro", 4, 0.6}}});
        v.push_back({{"postrock", "Post-Rock", "A long crescendo: quiet arpeggios, tremolo-picked guitars and a huge climax", 104, "major", "minor", 40}, 0.0,
                     {{"drums", "drums", "Drums", 0.78, 0, kRed}, {"bass", "bass", "Bass", 0.68, 0, kBlue},
                      {"pluck", "eguitar", "Clean Guitar", 0.5, -0.35, kTeal, "Clean Chorus"},
                      {"trem", "eguitar", "Tremolo Guitar", 0.5, 0.4, kOrange, "Crunch Rhythm+Ambient Wash"},
                      {"pad", "analog-strings", "Strings", 0.4, 0, kPurple}},
                     {{"Quiet", 8, 0.25}, {"Build", 8, 0.5}, {"Swell", 8, 0.75}, {"Climax", 8, 1.0}, {"Fade", 8, 0.3}}});
        v.push_back({{"blues", "Blues", "Twelve-bar shuffle: boogie bass, guitar comping and a lead", 96, "major", "minor", 52}, 0.6,
                     {{"drums", "drums", "Drums", 0.75, 0, kRed}, {"bass", "bass", "Bass", 0.72, 0, kBlue},
                      {"guitar", "eguitar", "Rhythm Guitar", 0.55, -0.35, kOrange, "Crunch Rhythm"}, {"keys", "organ", "Organ", 0.35, 0.35, kBrass},
                      {"lead", "eguitar", "Lead Guitar", 0.55, 0.1, kGreen, "High Gain Lead"}},
                     {{"Intro", 4, 0.5}, {"Verse", 12, 0.7}, {"Verse", 12, 0.75}, {"Solo", 12, 0.95}, {"Verse", 12, 0.8}, {"Outro", 4, 0.5}}});
        v.push_back({{"country", "Country / Folk", "Train beat, boom-chick bass, strummed acoustic and a twangy lead", 112, "major", "major", 44}, 0.0,
                     {{"drums", "drums", "Drums", 0.7, 0, kRed}, {"bass", "bass", "Bass", 0.72, 0, kBlue},
                      {"guitar", "aguitar", "Acoustic Guitar", 0.6, -0.3, kOrange}, {"keys", "piano", "Piano", 0.4, 0.3, kBrass},
                      {"lead", "eguitar", "Twang Guitar", 0.5, 0.1, kGreen, "Surf Spring"}},
                     kSongForm});
        // ---- hip hop, R&B, jazz and grooves
        v.push_back({{"hiphop", "Hip Hop (Boom Bap)", "Hard swung drums, a deep bass and a dusty piano loop; the hook carries the melody", 90, "minor", "minor", 56}, 0.35,
                     {{"drums", "drums", "Drums", 0.85, 0, kRed}, {"bass", "bass", "Bass", 0.75, 0, kBlue},
                      {"keys", "epiano", "Keys Loop", 0.55, -0.15, kBrass}, {"lead", "wt-lead", "Hook", 0.45, 0.1, kGreen}},
                     {{"Intro", 4, 0.5}, {"Verse", 16, 0.7}, {"Hook", 8, 0.9}, {"Verse", 16, 0.7}, {"Hook", 8, 0.95}, {"Outro", 4, 0.5}}});
        v.push_back({{"trap", "Trap", "Half-time drums with hat rolls, long 808 bass, dark bells and pads", 140, "minor", "harmonic", 52}, 0.0,
                     {{"drums", "drums", "Drums", 0.85, 0, kRed}, {"bass", "analog-bass", "808", 0.8, 0, kBlue},
                      {"pluck", "fm-bell", "Bells", 0.4, 0.2, kTeal}, {"pad", "wt-pad", "Pad", 0.35, 0, kPurple},
                      {"lead", "analog-lead", "Hook", 0.45, -0.1, kGreen}},
                     {{"Intro", 4, 0.4}, {"Hook", 8, 1.0}, {"Verse", 16, 0.75}, {"Hook", 8, 1.0}, {"Verse", 8, 0.75}, {"Hook", 8, 1.0}, {"Outro", 4, 0.4}}});
        v.push_back({{"rnb", "R&B / Soul", "Laid-back groove, seventh chords on electric piano, strings and a smooth lead", 88, "dorian", "minor", 44}, 0.25,
                     {{"drums", "drums", "Drums", 0.75, 0, kRed}, {"bass", "bass", "Bass", 0.72, 0, kBlue},
                      {"keys", "epiano", "Electric Piano", 0.55, -0.15, kBrass}, {"pad", "analog-strings", "Strings", 0.35, 0.15, kPurple},
                      {"lead", "wt-lead", "Lead", 0.5, 0.05, kGreen}},
                     kSongForm});
        v.push_back({{"jazz", "Jazz (Swing)", "Swung ride, walking bass, piano comping on ii-V-I and a horn melody", 132, "major", "dorian", 48}, 0.65,
                     {{"drums", "drums", "Drums", 0.65, 0, kRed}, {"bass", "bass", "Upright Bass", 0.75, 0, kBlue},
                      {"keys", "piano", "Piano", 0.55, -0.2, kBrass}, {"lead", "analog-brass", "Horn", 0.55, 0.15, kGreen}},
                     {{"Intro", 4, 0.5}, {"Head", 8, 0.7}, {"Head", 8, 0.75}, {"Solo", 16, 0.9}, {"Head", 8, 0.75}, {"Outro", 4, 0.5}}});
        v.push_back({{"bossa", "Bossa Nova", "Nylon guitar in the bossa rhythm, cross-stick clave, soft bass and flute", 130, "major", "minor", 40}, 0.0,
                     {{"drums", "drums", "Drums", 0.55, 0, kRed}, {"bass", "bass", "Bass", 0.65, 0, kBlue},
                      {"guitar", "aguitar", "Nylon Guitar", 0.6, -0.2, kOrange}, {"lead", "suling", "Flute", 0.5, 0.2, kGreen}},
                     {{"Intro", 4, 0.4}, {"Verse", 8, 0.6}, {"Chorus", 8, 0.8}, {"Verse", 8, 0.6}, {"Chorus", 8, 0.85}, {"Outro", 4, 0.4}}});
        v.push_back({{"reggae", "Reggae", "One-drop drums, guitar skank, organ bubble and a melodic bass", 76, "major", "minor", 44}, 0.15,
                     {{"drums", "drums", "Drums", 0.75, 0, kRed}, {"bass", "bass", "Bass", 0.8, 0, kBlue},
                      {"guitar", "eguitar", "Skank Guitar", 0.5, -0.35, kOrange, "Clean Chorus"}, {"keys", "organ", "Organ Bubble", 0.4, 0.35, kBrass},
                      {"lead", "analog-lead", "Melodica", 0.5, 0.05, kGreen}},
                     kSongForm});
        // ---- electronic
        const std::vector<SectionDef> clubForm{{"Intro", 8, 0.4}, {"Groove", 16, 0.8}, {"Break", 8, 0.3}, {"Peak", 16, 1.0}, {"Outro", 8, 0.4}};
        v.push_back({{"house", "House", "Four on the floor, offbeat open hats, piano stabs and a rolling bass", 124, "minor", "minor", 56}, 0.0,
                     {{"drums", "drums", "Drums", 0.85, 0, kRed}, {"bass", "analog-bass", "Bass", 0.72, 0, kBlue},
                      {"keys", "piano", "House Piano", 0.5, 0.1, kBrass}, {"pad", "wt-pad", "Pad", 0.35, 0, kPurple},
                      {"lead", "wt-lead", "Lead", 0.4, -0.1, kGreen}},
                     clubForm});
        v.push_back({{"techno", "Techno", "Driving kick, rolling sixteenth bass, hypnotic stabs; few chords", 130, "minor", "minor", 56}, 0.0,
                     {{"drums", "drums", "Drums", 0.9, 0, kRed}, {"bass", "analog-bass", "Rolling Bass", 0.7, 0, kBlue},
                      {"pluck", "wt-pluck", "Stab", 0.45, 0.2, kTeal}, {"pad", "wt-pad", "Atmosphere", 0.3, 0, kPurple}},
                     clubForm});
        v.push_back({{"dnb", "Drum and Bass", "Fast two-step breakbeat, a long reese bass, pads and a lead", 172, "minor", "minor", 64}, 0.0,
                     {{"drums", "drums", "Drums", 0.85, 0, kRed}, {"bass", "analog-bass", "Reese Bass", 0.72, 0, kBlue},
                      {"pad", "wt-pad", "Pad", 0.4, 0, kPurple}, {"lead", "wt-lead", "Lead", 0.45, 0.1, kGreen}},
                     {{"Intro", 8, 0.4}, {"Build", 8, 0.7}, {"Drop", 16, 1.0}, {"Break", 8, 0.3}, {"Build", 8, 0.75}, {"Drop", 16, 1.0}}});
        v.push_back({{"synthwave", "Synthwave", "Eighties drums with big snares, octave bass, arpeggios and an analog lead", 100, "minor", "minor", 52}, 0.0,
                     {{"drums", "drums", "Drums", 0.8, 0, kRed}, {"bass", "analog-bass", "Octave Bass", 0.7, 0, kBlue},
                      {"pluck", "wt-pluck", "Arpeggio", 0.45, -0.25, kTeal}, {"pad", "analog-strings", "Strings", 0.4, 0.2, kPurple},
                      {"lead", "analog-lead", "Lead", 0.55, 0.05, kGreen}},
                     kSongForm});
        v.push_back({{"cinematic", "Cinematic", "Strings, a piano ostinato, epic toms and horn swells that build to a climax", 84, "minor", "minor", 40}, 0.0,
                     {{"drums", "drums", "Epic Drums", 0.75, 0, kRed}, {"keys", "piano", "Piano Ostinato", 0.5, -0.2, kBrass},
                      {"pad", "analog-strings", "Strings", 0.55, 0.15, kPurple}, {"brass", "analog-brass", "Horns", 0.5, 0.1, kPink},
                      {"bass", "analog-bass", "Low Strings", 0.55, 0, kBlue}, {"lead", "analog-strings", "Theme", 0.5, 0, kGreen}},
                     {{"Opening", 8, 0.3}, {"Rise", 8, 0.55}, {"Theme", 8, 0.8}, {"Climax", 8, 1.0}, {"Resolution", 8, 0.4}}});
        // ---- Indonesia
        v.push_back({{"keroncong", "Keroncong", "Cak and cuk on the off-beats, a plucked cello bass, violin and flute", 104, "major", "minor", 44}, 0.0,
                     {{"bass", "bass", "Cello", 0.7, 0, kBlue}, {"guitar", "aguitar", "Cak and Cuk", 0.55, -0.3, kOrange},
                      {"pluck", "aguitar", "Guitar", 0.45, 0.3, kTeal}, {"pad", "analog-strings", "Violin", 0.35, 0.15, kPurple},
                      {"lead", "suling", "Flute", 0.55, 0.05, kGreen}},
                     {{"Intro", 4, 0.5}, {"Verse", 8, 0.6}, {"Chorus", 8, 0.8}, {"Interlude", 4, 0.7}, {"Verse", 8, 0.6}, {"Chorus", 8, 0.85},
                      {"Outro", 4, 0.5}}});
        v.push_back({{"campursari", "Campursari (Jawa)", "Javanese pop: kendang, bass and keyboard with saron, gong and suling", 116, "slendro", "pelog", 44}, 0.0,
                     {{"perc", "kendang", "Kendang", 0.8, 0, kRed}, {"bass", "bass", "Bass", 0.72, 0, kBlue},
                      {"keys", "organ", "Keyboard", 0.4, 0.3, kBrass}, {"balungan", "saron", "Saron", 0.55, -0.25, kOrange},
                      {"ens:Colotomy", "gong", "Gong and Kenong", 0.6, 0, kPurple}, {"lead", "suling", "Suling", 0.55, 0.05, kGreen}},
                     {{"Buka", 2, 0.5}, {"Verse", 8, 0.7}, {"Reff", 8, 0.9}, {"Verse", 8, 0.7}, {"Reff", 8, 0.95}, {"Suwuk", 4, 0.4}}});
        v.push_back({{"jaipong", "Jaipongan (Sunda)", "Busy kendang over saron, bonang and gong in salendro, with suling", 120, "slendro", "degung", 32}, 0.0,
                     {{"perc", "kendang", "Kendang", 0.85, 0, kRed}, {"balungan", "saron", "Saron", 0.6, 0, kBrass},
                      {"ens:Bonang", "bonang", "Bonang", 0.5, -0.25, kTeal}, {"ens:Colotomy", "gong", "Gong", 0.65, 0, kPurple},
                      {"lead", "suling", "Suling", 0.55, 0.1, kGreen}},
                     {{"Pangkat", 2, 0.6}, {"Lagu A", 8, 0.8}, {"Kendang", 4, 1.0}, {"Lagu B", 8, 0.9}, {"Panutup", 4, 0.5}}});
        v.push_back({{"joged", "Joged Bumbung (Bali)", "Bamboo gamelan: jegog melody, kotekan, kendang and a grantang tune", 136, "selisir", "selisir", 32}, 0.0,
                     {{"balungan", "jegog", "Jegog", 0.65, 0, kBrass}, {"ens:Kotekan", "gender", "Kotekan", 0.5, 0, kOrange},
                      {"ens:Colotomy", "gong", "Gong", 0.6, 0, kPurple}, {"perc", "kendang", "Kendang", 0.75, 0, kRed},
                      {"lead", "bamboo", "Grantang", 0.5, 0.15, kGreen}},
                     {{"Pengawit", 4, 0.5}, {"Pengecet", 8, 0.8}, {"Angsel", 4, 1.0}, {"Pengecet", 8, 0.9}, {"Pekaad", 8, 0.6}}});
        // ---- India
        v.push_back({{"bollywood", "Bollywood", "Filmi song: tabla keherwa, strings, guitar, sitar and bansuri", 100, "harmonic", "bhairav", 48}, 0.0,
                     {{"perc", "tabla", "Tabla", 0.8, 0, kRed}, {"bass", "bass", "Bass", 0.68, 0, kBlue},
                      {"guitar", "aguitar", "Guitar", 0.45, -0.3, kOrange}, {"pad", "analog-strings", "Strings", 0.45, 0.2, kPurple},
                      {"lead", "sitar", "Sitar", 0.6, -0.05, kGreen}, {"lead2", "bansuri", "Bansuri", 0.45, 0.2, kTeal}},
                     kSongForm});
        v.push_back({{"bhangra", "Bhangra", "Punjabi dhol chaal with kick and clap, bass, strings and a tumbi-style lead", 100, "major", "minor", 44}, 0.0,
                     {{"drums", "drums", "Drums", 0.7, 0, kRed}, {"perc", "tabla", "Dhol", 0.85, 0, kPink}, {"bass", "bass", "Bass", 0.72, 0, kBlue},
                      {"pad", "analog-strings", "Strings", 0.35, 0.2, kPurple}, {"lead", "sitar", "Tumbi", 0.6, 0.05, kGreen}},
                     kSongForm});
        return v;
    }();
    return g;
}

// Genres whose guitars play the intro and the bridge too.
bool guitarsAlways(const std::string& g)
{
    static const char* v[] = {"funk", "metal", "punk", "shoegaze", "mathrock", "postrock", "blues", "reggae", "bossa", "keroncong", "country"};
    return std::any_of(std::begin(v), std::end(v), [&](const char* x) { return g == x; });
}
// Genres whose pad plays in every section.
bool padsAlways(const std::string& g)
{
    static const char* v[] = {"ambient", "edm", "shoegaze", "postrock", "trap", "techno", "house", "dnb", "synthwave", "cinematic", "rnb"};
    return std::any_of(std::begin(v), std::end(v), [&](const char* x) { return g == x; });
}
// Seventh chords on the keys.
bool sevenths(const std::string& g)
{
    static const char* v[] = {"lofi", "rnb", "jazz", "bossa", "house", "hiphop"};
    return std::any_of(std::begin(v), std::end(v), [&](const char* x) { return g == x; });
}

const GenreDef& genreDef(const std::string& id)
{
    for (const auto& g : genres()) if (g.info.id == id) return g;
    return genres().front();
}

// ------------------------------------------------------------------ helpers

struct Rng {
    std::mt19937 g;
    explicit Rng(unsigned s) : g(s) {}
    double uni() { return std::uniform_real_distribution<double>(0.0, 1.0)(g); }
    int pick(int n) { return n <= 1 ? 0 : std::uniform_int_distribution<int>(0, n - 1)(g); }
    bool chance(double p) { return uni() < p; }
};

unsigned hashOf(const std::string& s, unsigned seed)
{
    unsigned h = 2166136261u ^ seed;
    for (unsigned char c : s) { h ^= c; h *= 16777619u; }
    return h;
}

int wrap(int d, int n) { return ((d % n) + n) % n; }

struct Ctx {
    Ctx(const ComposeRequest& r, const GenreDef& g) : req(r), genre(g) {}
    const ComposeRequest& req;
    const GenreDef& genre;
    int n = 7;                // notes per octave
    bool chords7 = true;      // the scale has 7 notes: triads by thirds
    double swing = 0;
    std::vector<Section> sections;
    std::vector<double> energy; // per section
    int bars = 32;
};

double sectionEnergy(const Ctx& c, size_t s) { return std::clamp(c.energy[s] * (0.55 + 0.75 * c.req.energy), 0.05, 1.0); }

int chordAt(const Ctx& c, double beat)
{
    for (const auto& s : c.sections)
        if (beat >= s.start - 1e-9 && beat < s.end() - 1e-9 && !s.chords.empty()) {
            const size_t bar = static_cast<size_t>((beat - s.start) / 4.0);
            return s.chords[std::min(bar, s.chords.size() - 1)];
        }
    return 0;
}

// Chord tones as scale steps (root, third, fifth[, seventh]); for 5-note scales the root and the next step but one.
std::vector<int> chordTones(const Ctx& c, int root, bool seventh = false)
{
    if (!c.chords7) return {root, root + 2, root + 3};
    std::vector<int> t{root, root + 2, root + 4};
    if (seventh) t.push_back(root + 6);
    return t;
}

// Each tone moved by octaves as close as possible to `center`.
std::vector<int> voice(const Ctx& c, std::vector<int> tones, int center)
{
    for (int& t : tones) {
        while (t - center > c.n / 2) t -= c.n;
        while (center - t > c.n / 2) t += c.n;
    }
    std::sort(tones.begin(), tones.end());
    return tones;
}

void add(std::vector<Note>& v, double start, double len, int degree, double vel)
{
    Note x;
    x.start = start;
    x.length = std::max(0.03, len);
    x.degree = degree;
    x.velocity = std::clamp(vel, 0.05, 1.0);
    v.push_back(x);
}

// ------------------------------------------------------------------ the form and chords

std::vector<std::vector<int>> progressions(const Ctx& c, bool sad, const std::string& section)
{
    const std::string& g = c.genre.info.id;
    if (g == "raga") return {{0, 0, 0, 0}};
    if (g == "maqam") return {{0, 0, 3, 0}, {0, 6, 0, 4}, {0, 3, 4, 0}};
    if (!c.chords7) return {{0, 0, 0, 0}, {0, 2, 0, 3}, {0, 3, 2, 0}}; // pentatonic: a tonal centre that moves a little
    if (g == "dangdut") return {{0, 3, 4, 0}, {0, 0, 3, 4}, {5, 3, 4, 0}};
    if (g == "lofi") return {{1, 4, 0, 0}, {3, 2, 1, 4}, {0, 5, 1, 4}};
    if (g == "funk") return {{0, 0, 3, 3}, {0, 3, 0, 4}};
    if (g == "blues") return {{0, 0, 0, 0, 3, 3, 0, 0, 4, 3, 0, 4}};
    if (g == "metal") return {{0, 5, 6, 0}, {0, 0, 5, 6}, {0, 3, 5, 4}};
    if (g == "punk") return {{0, 4, 5, 3}, {0, 3, 4, 3}, {0, 3, 0, 4}};
    if (g == "alternative") return {{5, 3, 0, 4}, {0, 2, 3, 3}, {0, 5, 3, 4}};
    if (g == "shoegaze") return {{0, 3, 0, 3}, {0, 5, 3, 3}, {3, 0, 4, 5}};
    if (g == "mathrock") return {{0, 3, 1, 4}, {3, 4, 2, 5}, {0, 6, 5, 3}};
    if (g == "postrock") return {{0, 0, 3, 3}, {5, 3, 0, 4}, {0, 4, 5, 3}};
    if (g == "hiphop") return {{0, 0, 3, 3}, {0, 5, 3, 4}, {0, 6, 5, 6}};
    if (g == "trap") return {{0, 5, 6, 4}, {0, 0, 5, 5}, {0, 3, 5, 4}};
    if (g == "rnb") return {{1, 4, 0, 5}, {3, 2, 1, 4}, {0, 5, 1, 4}};
    if (g == "jazz") return {{1, 4, 0, 0}, {0, 5, 1, 4}, {2, 5, 1, 4}};
    if (g == "bossa") return {{1, 4, 0, 0}, {0, 1, 4, 0}, {0, 5, 1, 4}};
    if (g == "reggae") return {{0, 3, 4, 3}, {0, 4, 3, 4}, {0, 5, 3, 4}};
    if (g == "house") return {{0, 3, 5, 4}, {0, 6, 5, 6}, {0, 5, 3, 4}};
    if (g == "techno") return {{0, 0, 0, 0}, {0, 0, 5, 5}};
    if (g == "dnb") return {{0, 5, 3, 4}, {0, 0, 5, 6}};
    if (g == "synthwave") return {{0, 5, 2, 6}, {0, 3, 5, 4}};
    if (g == "cinematic") return {{0, 5, 2, 6}, {0, 3, 5, 4}, {5, 3, 0, 4}};
    if (g == "country") return {{0, 3, 4, 0}, {0, 0, 3, 4}, {0, 4, 3, 0}};
    if (g == "keroncong") return {{0, 3, 4, 0}, {0, 5, 1, 4}, {0, 0, 4, 4}};
    if (g == "bollywood") return {{0, 3, 4, 0}, {0, 5, 3, 4}, {0, 6, 5, 4}};
    if (g == "bhangra") return {{0, 0, 3, 4}, {0, 4, 3, 4}, {0, 6, 5, 6}};
    if (section == "Bridge" || section == "Break") return sad ? std::vector<std::vector<int>>{{3, 4, 5, 4}, {5, 6, 3, 4}}
                                                              : std::vector<std::vector<int>>{{3, 4, 2, 5}, {5, 3, 4, 4}};
    if (sad) return {{0, 5, 2, 6}, {0, 3, 4, 0}, {0, 6, 5, 6}, {5, 3, 0, 4}};
    return {{0, 4, 5, 3}, {0, 3, 4, 4}, {0, 5, 3, 4}, {3, 4, 0, 0}, {0, 3, 0, 4}};
}

void buildForm(Ctx& c, bool sad)
{
    const auto& form = c.genre.form;
    int total = 0;
    for (const auto& f : form) total += f.bars;
    const int want = c.bars;
    std::vector<std::pair<const SectionDef*, int>> plan;
    if (want >= total) {
        // Longer: repeat the middle of the form (not the intro and outro).
        for (const auto& f : form) plan.push_back({&f, f.bars});
        int extra = want - total;
        size_t at = form.size() > 2 ? form.size() - 1 : form.size();
        size_t from = form.size() > 2 ? 1 : 0;
        while (extra > 0) {
            for (size_t i = from; i + (form.size() > 2 ? 1 : 0) < form.size() && extra > 0; ++i) {
                const int b = std::min(form[i].bars, extra);
                plan.insert(plan.begin() + static_cast<std::ptrdiff_t>(at++), {&form[i], b});
                extra -= b;
            }
        }
    } else {
        // Shorter: every section shrinks in proportion (at least 2 bars), the last one takes the rest.
        int used = 0;
        for (size_t i = 0; i < form.size(); ++i) {
            int b = static_cast<int>(std::lround(form[i].bars * static_cast<double>(want) / total / 2.0)) * 2;
            if (b < 2) continue;
            if (used + b > want) b = want - used;
            if (b <= 0) break;
            plan.push_back({&form[i], b});
            used += b;
        }
        if (plan.empty()) plan.push_back({&form[std::min<size_t>(2, form.size() - 1)], want});
        else plan.back().second += want - used;
    }
    double at = 0;
    std::map<std::string, std::vector<int>> chordsByName; // same name = same chords
    for (const auto& [def, b] : plan) {
        Section s;
        s.name = def->name;
        s.start = at;
        s.length = b * 4.0;
        auto it = chordsByName.find(s.name);
        if (it == chordsByName.end()) {
            Rng r(hashOf("chords:" + s.name, c.req.seed));
            const auto ps = progressions(c, sad, s.name);
            it = chordsByName.emplace(s.name, ps[static_cast<size_t>(r.pick(static_cast<int>(ps.size())))]).first;
        }
        for (int bar = 0; bar < b; ++bar) s.chords.push_back(it->second[static_cast<size_t>(bar) % it->second.size()]);
        c.sections.push_back(s);
        c.energy.push_back(def->energy);
        at += s.length;
    }
}

// ------------------------------------------------------------------ session players

using Notes = std::vector<Note>;

// Drum kit rows: 0 kick, 1 snare, 2 hat, 3 open hat, 4 clap, 5 tom.
void drummer(const Ctx& c, Rng& r, Notes& out)
{
    const std::string& g = c.genre.info.id;
    for (size_t si = 0; si < c.sections.size(); ++si) {
        const Section& s = c.sections[si];
        const double e = sectionEnergy(c, si);
        const bool intro = s.name == "Intro" || s.name == "Opening";
        if (intro && g == "ballad") continue;
        const int bars = static_cast<int>(s.length / 4);
        for (int bar = 0; bar < bars; ++bar) {
            const double t0 = s.start + bar * 4.0;
            const bool last = bar == bars - 1;
            const double vel = 0.55 + 0.4 * e;
            const char* kick = "x.......x.x.....";
            const char* snare = "....x.......x...";
            const char* clap = "................";
            const char* hat = "x.x.x.x.x.x.x.x.";
            const char* open = "................";
            if (g == "rock") { kick = "x.....x.x......."; }
            if (g == "ballad") { kick = "x.........x....."; hat = "x...x...x...x..."; }
            if (g == "edm") {
                kick = "x...x...x...x..."; snare = "................"; clap = "....x.......x...";
                open = "..x...x...x...x."; hat = e > 0.8 ? "xxxxxxxxxxxxxxxx" : "x.x.x.x.x.x.x.x.";
                if (s.name == "Break") { kick = "................"; open = "................"; }
                if (s.name == "Build") { // a snare roll that speeds up
                    kick = bar < bars / 2 ? "x...x...x...x..." : "x.x.x.x.x.x.x.x.";
                    snare = bar < bars / 2 ? "....x.......x..." : (bar < bars - 1 ? "x.x.x.x.x.x.x.x." : "xxxxxxxxxxxxxxxx");
                    clap = "................";
                }
            }
            if (g == "lofi") { kick = "x......x..x....."; hat = "x.x.x.x.x.x.x.x."; }
            if (g == "funk") { kick = "x..x..x...x..x.."; snare = "....x..x.x..x..x"; hat = "xxxxxxxxxxxxxxxx"; }
            const bool club = g == "edm" || g == "house" || g == "techno" || g == "dnb";
            if (g == "metal") {
                kick = e > 0.85 ? "xxxxxxxxxxxxxxxx" : "x.x.x.x.x.x.x.x.";
                if (s.name == "Breakdown") { kick = "x..x..x...x..x.."; snare = "........x......."; hat = "x...x...x...x..."; }
                else if (s.name == "Intro") { kick = "x..x..x...x....."; }
            }
            if (g == "punk") {
                kick = "x.x...x.x.x...x.";
                if (e > 0.85) { kick = "x...x...x...x..."; snare = "..x...x...x...x."; } // skate beat
            }
            if (g == "alternative") { kick = "x.....x...x....."; if (e > 0.85) { open = "..x...x...x...x."; hat = "x...x...x...x..."; } }
            if (g == "shoegaze" || g == "postrock") {
                kick = "x.......x.x.....";
                hat = "x...x...x...x...";
                if (e > 0.85) { open = "x.x.x.x.x.x.x.x."; hat = "................"; kick = "x.x.x.x.x.x.x.x."; }
            }
            if (g == "mathrock") {
                kick = bar % 2 == 0 ? "x..x..x.x..x..x." : "x.x..x..x..x.x..";
                snare = bar % 2 == 0 ? "......x.......x." : "....x.....x.....";
                if (s.name == "Breakdown") { kick = "x.....x.....x..."; snare = "...x.....x.....x"; } // threes against four
            }
            if (g == "hiphop") { kick = "x......x.x......"; hat = "x.x.x.x.x.x.x.x."; }
            if (g == "trap") { kick = "x.....x...x....."; snare = "................"; clap = "........x......."; hat = "x.x.x.x.x.x.xxxx"; }
            if (g == "rnb") { kick = "x......x..x....."; hat = "xxxxxxxxxxxxxxxx"; }
            if (g == "blues") { kick = "x.......x......."; }
            if (g == "reggae") { kick = "........x......."; snare = "........x......."; hat = "..x...x...x...x."; } // one drop
            if (g == "house") { kick = "x...x...x...x..."; snare = "................"; clap = "....x.......x..."; open = "..x...x...x...x."; hat = "xxxxxxxxxxxxxxxx"; }
            if (g == "techno") { kick = "x...x...x...x..."; snare = "................"; clap = "............x..."; open = "..x...x...x...x."; hat = "xxxxxxxxxxxxxxxx"; }
            if (g == "dnb") { kick = "x.........x....."; snare = "....x..x....x..x"; hat = "x.x.x.x.x.x.x.x."; }
            if (club && (s.name == "Break" || s.name == "Intro")) { kick = s.name == "Break" ? "................" : kick; snare = "................"; clap = "................"; }
            if (club && g != "edm" && s.name == "Build") snare = bar < bars - 1 ? "x.x.x.x.x.x.x.x." : "xxxxxxxxxxxxxxxx";
            if (g == "synthwave") { kick = e > 0.85 ? "x...x...x...x..." : "x.......x.x....."; clap = snare; hat = "xxxxxxxxxxxxxxxx"; }
            if (g == "bossa") { kick = "x..xx..xx..xx..x"; snare = "x..x..x...x..x.."; } // cross-stick clave
            if (g == "bhangra") { kick = "x...x...x...x..."; snare = "................"; clap = "....x.......x..."; }
            if (g == "jazz" || g == "country" || g == "cinematic") {
                // Played below, by hand.
                kick = snare = clap = hat = open = "................";
                if (g == "jazz") {
                    for (int beat = 0; beat < 4; ++beat) { // ride: ding, ding-a ding
                        add(out, t0 + beat, 0.3, 2, vel * (beat % 2 ? 0.75 : 0.6));
                        if (beat % 2 == 1) add(out, t0 + beat + 0.5, 0.2, 2, vel * 0.5);
                        add(out, t0 + beat, 0.2, 0, vel * 0.25);                   // feathered kick
                        if (r.chance(0.15 + 0.35 * c.req.complexity)) add(out, t0 + beat + 0.5, 0.1, 1, vel * (0.25 + 0.4 * r.uni())); // comping
                    }
                    if (last && si + 1 < c.sections.size()) add(out, t0 + 3.5, 0.2, 1, vel);
                } else if (g == "country") { // train beat: brushed snare sixteenths, accents on 2 and 4
                    for (int st = 0; st < 16; ++st) add(out, t0 + st * 0.25, 0.1, 1, vel * (st % 8 == 4 ? 0.95 : 0.3));
                    add(out, t0, 0.2, 0, vel);
                    add(out, t0 + 2, 0.2, 0, vel * 0.9);
                } else if (e >= 0.35) { // cinematic: tom ostinato, kick and snare at the climax
                    const char* toms = "x..x..x.x..x..x.";
                    for (int st = 0; st < 16; ++st)
                        if (toms[st] == 'x') add(out, t0 + st * 0.25, 0.4, 5, vel * (st % 8 == 0 ? 1.0 : 0.7));
                    if (e > 0.75) { add(out, t0, 0.5, 0, vel); add(out, t0 + 2, 0.5, 0, vel * 0.9); add(out, t0 + 3, 0.3, 1, vel); }
                    if (bar == 0 && e > 0.75) add(out, t0, 2.0, 3, 0.9);
                }
                continue;
            }
            if (g == "trap" && last) // a hat roll in thirty-seconds before the next section
                for (int k = 0; k < 8; ++k) add(out, t0 + 3.0 + k * 0.125, 0.06, 2, vel * (0.5 + 0.05 * k));
            if (e < 0.35 && !club) { snare = "................"; kick = "x..............."; }
            else if (e > 0.75 && g == "pop") hat = "xxxxxxxxxxxxxxxx";
            const bool fill = last && c.req.complexity > 0.25 && si + 1 < c.sections.size() && !club && g != "trap" && g != "reggae";
            for (int st = 0; st < 16; ++st) {
                const double t = t0 + st * 0.25;
                const bool inFill = fill && st >= (c.req.complexity > 0.6 ? 8 : 12);
                if (inFill) {
                    if (st % 2 == 0 || c.req.complexity > 0.5) add(out, t, 0.2, st < 12 ? 1 : 5, vel * (0.75 + 0.02 * st));
                    if (st == 8 || st == 12) add(out, t, 0.2, 0, vel);
                    continue;
                }
                if (kick[st] == 'x') add(out, t, 0.2, 0, vel + 0.05);
                if (snare[st] == 'x') {
                    double sv = vel;
                    if (g == "funk" && st % 4 != 0) sv = vel * 0.45;
                    if ((g == "dnb" && st % 4 != 0) || g == "bossa" || g == "reggae") sv = vel * 0.5; // ghosts, cross-stick
                    add(out, t, 0.2, 1, sv);
                }
                if (clap[st] == 'x') add(out, t, 0.2, 4, vel);
                if (hat[st] == 'x' && !(open[st] == 'x')) add(out, t, 0.1, 2, vel * (st % 4 == 0 ? 0.8 : 0.55) * (0.9 + 0.2 * r.uni()));
                if (open[st] == 'x') add(out, t, 0.2, 3, vel * 0.7);
            }
            if (bar == 0 && (s.name == "Chorus" || s.name == "Drop" || s.name == "Peak" || s.name == "Hook" || s.name == "Climax")) add(out, t0, 1.0, 3, 0.9); // crash
        }
    }
}

// Hand percussion: kendang (Dhah 0, Tak 1, Tung 2, Ket 3), tabla (Ge 0, Na 1, Tin 2, Ke 3), darbuka (Doum 0, Tek 1, Ka 2).
void percussionist(const Ctx& c, Rng& r, Notes& out)
{
    const std::string& g = c.genre.info.id;
    for (size_t si = 0; si < c.sections.size(); ++si) {
        const Section& s = c.sections[si];
        const double e = sectionEnergy(c, si);
        const double vel = 0.55 + 0.4 * e;
        const int bars = static_cast<int>(s.length / 4);
        if ((g == "raga" && s.name == "Alap") || (g == "maqam" && s.name == "Taqsim")) continue; // free time: no drums
        for (int bar = 0; bar < bars; ++bar) {
            const double t0 = s.start + bar * 4.0;
            const bool last = bar == bars - 1 && si + 1 < c.sections.size();
            if (g == "dangdut" || g == "campursari") {
                // Koplo: deep "dhut" with the slapped "tak", ghost "ket" in between.
                const char* p = e > 0.7 ? "D.k.T.kDk.TkD.Tk" : "D...T..D..T.D.T.";
                for (int st = 0; st < 16; ++st) {
                    const char ch = p[st];
                    if (ch == 'D') add(out, t0 + st * 0.25, 0.3, 0, vel);
                    else if (ch == 'T') add(out, t0 + st * 0.25, 0.2, 1, vel * 0.95);
                    else if (ch == 'k') add(out, t0 + st * 0.25, 0.1, 3, vel * 0.4);
                }
                if (last && c.req.complexity > 0.3) for (int st = 8; st < 16; ++st) add(out, t0 + st * 0.25, 0.15, st % 2 ? 1 : 2, vel * 0.9);
            } else if (g == "jaipong") {
                // Jaipongan: the kendang leads, busier in its own section.
                const bool solo = s.name == "Kendang";
                const char* p = solo ? "DkTkD.TkDkT.DTkT" : (bar % 2 ? "D..kT.k.D.kTk.T." : "D.kTk.D.T.kDk.T.");
                for (int st = 0; st < 16; ++st) {
                    const char ch = p[st];
                    if (ch == 'D') add(out, t0 + st * 0.25, 0.3, 0, vel);
                    else if (ch == 'T') add(out, t0 + st * 0.25, 0.2, 1, vel * 0.95);
                    else if (ch == 'k') add(out, t0 + st * 0.25, 0.1, 3, vel * 0.5);
                }
            } else if (g == "bollywood") {
                // Keherwa (8 matras in eighths): Dha Ge Na Ti Na Ka Dhi Na. Rows: Ge 0, Na 1, Tin 2, Ke 3.
                static const char* bols[8] = {"Dha", "Ge", "Na", "Ti", "Na", "Ka", "Dhi", "Na"};
                for (int m = 0; m < 8; ++m) {
                    const std::string b = bols[m];
                    const double t = t0 + m * 0.5, v = vel * (m == 0 ? 1.0 : 0.8);
                    if (b == "Dha" || b == "Ge" || b == "Dhi") add(out, t, 0.4, 0, v);
                    if (b == "Dha" || b == "Na") add(out, t, 0.2, 1, v * 0.9);
                    if (b == "Ti" || b == "Dhi") add(out, t, 0.2, 2, v * 0.85);
                    if (b == "Ka") add(out, t, 0.1, 3, v * 0.6);
                }
            } else if (g == "bhangra") {
                // Dhol chaal: the bass side (row 0) and the stick side (row 1).
                const char* p = "D..tD.t.D..tD.tt";
                for (int st = 0; st < 16; ++st) {
                    if (p[st] == 'D') add(out, t0 + st * 0.25, 0.3, 0, vel);
                    else if (p[st] == 't') add(out, t0 + st * 0.25, 0.2, 1, vel * 0.85);
                }
            } else if (g == "gamelan_jawa" || g == "degung" || g == "gamelan_bali" || g == "joged") {
                const bool bali = g == "gamelan_bali" || g == "joged";
                const char* p = bali ? "T.k.D.k.T.k.D.kT" : "D...t.T.D...t.T.";
                for (int st = 0; st < 16; ++st) {
                    const char ch = p[st];
                    if (ch == 'D') add(out, t0 + st * 0.25, 0.3, 0, vel);
                    if (ch == 'T') add(out, t0 + st * 0.25, 0.2, 1, vel * 0.9);
                    if (ch == 't') add(out, t0 + st * 0.25, 0.2, 2, vel * 0.7);
                    if (ch == 'k' && (bali || c.req.complexity > 0.5)) add(out, t0 + st * 0.25, 0.1, 3, vel * 0.45);
                }
            } else if (g == "raga") {
                // Teental: 16 matras over four bars (one matra per beat).
                static const char* bols[16] = {"Dha", "Dhin", "Dhin", "Dha", "Dha", "Dhin", "Dhin", "Dha",
                                               "Dha", "Tin", "Tin", "Ta", "Ta", "Dhin", "Dhin", "Dha"};
                const double speed = s.name == "Jhala" ? 2.0 : 1.0;
                for (int m = 0; m < 4 * static_cast<int>(speed); ++m) {
                    const int matra = (bar * 4 * static_cast<int>(speed) + m) % 16;
                    const double t = t0 + m / speed;
                    const std::string b = bols[matra];
                    const double v = vel * (matra == 0 ? 1.0 : 0.8);
                    if (b == "Dha" || b == "Dhin") add(out, t, 0.4, 0, v);
                    if (b == "Dha" || b == "Ta") add(out, t, 0.2, 1, v);
                    if (b == "Dhin" || b == "Tin") add(out, t, 0.2, 2, v * 0.9);
                    if (c.req.complexity > 0.4 && r.chance(0.5 * c.req.complexity)) add(out, t + 0.5 / speed, 0.1, 3, v * 0.5);
                }
            } else if (g == "maqam") {
                // Maqsum: Doum Tek . Tek Doum . Tek .
                const char* p = "D.T...T.D...T...";
                for (int st = 0; st < 16; ++st) {
                    if (p[st] == 'D') add(out, t0 + st * 0.25, 0.3, 0, vel);
                    else if (p[st] == 'T') add(out, t0 + st * 0.25, 0.2, 1, vel * 0.9);
                    else if (c.req.complexity > 0.35 && st % 2 == 1 && r.chance(0.3 + 0.5 * e)) add(out, t0 + st * 0.25, 0.1, 2, vel * 0.4);
                }
            }
        }
    }
}

void bassist(const Ctx& c, Rng& r, Notes& out)
{
    const std::string& g = c.genre.info.id;
    for (size_t si = 0; si < c.sections.size(); ++si) {
        const Section& s = c.sections[si];
        const double e = sectionEnergy(c, si);
        const double vel = 0.6 + 0.35 * e;
        const int bars = static_cast<int>(s.length / 4);
        if ((s.name == "Intro" || s.name == "Taqsim" || s.name == "Opening") && e < 0.45) continue;
        for (int bar = 0; bar < bars; ++bar) {
            const double t0 = s.start + bar * 4.0;
            const int root = wrap(chordAt(c, t0), c.n);
            const int fifth = c.chords7 ? root + 4 : root + 3;
            const int next = wrap(chordAt(c, t0 + 4.0), c.n);
            if (g == "metal" || g == "mathrock") { // with the kick
                const char* p = g == "mathrock" ? (bar % 2 == 0 ? "x..x..x.x..x..x." : "x.x..x..x..x.x..")
                                                : (s.name == "Breakdown" ? "x..x..x...x..x.." : (e > 0.85 ? "xxxxxxxxxxxxxxxx" : "x.x.x.x.x.x.x.x."));
                for (int st = 0; st < 16; ++st)
                    if (p[st] == 'x') add(out, t0 + st * 0.25, 0.2, (g == "mathrock" && st >= 8 && st % 3 == 2) ? fifth : root, vel * (st % 4 == 0 ? 1.0 : 0.8));
            } else if (g == "jazz" || g == "blues") {
                if (g == "blues") { // boogie: root, third, fifth, sixth and back, in swung eighths
                    const int third = c.chords7 ? root + 2 : root + 1, six = c.chords7 ? root + 5 : root + 4;
                    const int line[8] = {root, root, third, third, fifth, fifth, six, fifth};
                    for (int k = 0; k < 8; ++k) add(out, t0 + k * 0.5, 0.45, line[k], vel * (k % 2 ? 0.75 : 0.95));
                } else { // walking quarters: root, a chord tone, another, a step into the next chord
                    const int a2 = r.chance(0.5) ? root + 2 : root + 1;
                    const int a3 = r.chance(0.5) ? fifth : root + 2;
                    const int approach = next + (r.chance(0.5) ? 1 : -1);
                    for (int k = 0; k < 4; ++k) add(out, t0 + k, 0.9, k == 0 ? root : (k == 1 ? a2 : (k == 2 ? a3 : approach)), vel * (k == 0 ? 1.0 : 0.85));
                }
            } else if (g == "hiphop" || g == "rnb") {
                add(out, t0, 1.6, root, vel);
                add(out, t0 + 1.75, 0.5, root, vel * 0.7);
                add(out, t0 + 2.25, 0.9, r.chance(0.5) ? fifth : root + c.n, vel * 0.8);
                if (g == "rnb" && next != root) add(out, t0 + 3.5, 0.45, next > root ? next - 1 : next + 1, vel * 0.7);
            } else if (g == "trap") { // 808: long notes on the kicks, the last one slides an octave
                add(out, t0, 1.4, root, vel);
                add(out, t0 + 1.5, 1.0, root, vel * 0.9);
                add(out, t0 + 2.5, 1.4, bar % 2 ? root + c.n : root, vel * 0.9);
            } else if (g == "reggae") { // drops beat 1, melodic
                add(out, t0 + 0.5, 0.45, root, vel);
                add(out, t0 + 1.0, 0.9, root, vel * 0.9);
                add(out, t0 + 2.0, 0.45, fifth, vel * 0.85);
                add(out, t0 + 2.5, 0.45, root + (c.chords7 ? 2 : 1), vel * 0.8);
                add(out, t0 + 3.0, 0.9, root + c.n, vel * 0.8);
            } else if (g == "techno") { // rolling: the three sixteenths after each kick
                for (int st = 0; st < 16; ++st) if (st % 4 != 0) add(out, t0 + st * 0.25, 0.18, root, vel * (st % 4 == 2 ? 0.9 : 0.65));
            } else if (g == "dnb") { // reese: long notes
                add(out, t0, 2.4, root, vel);
                add(out, t0 + 2.5, 1.4, bar % 2 ? next : root, vel * 0.9);
            } else if (g == "synthwave") { // driving eighths in octaves
                for (int k = 0; k < 8; ++k) add(out, t0 + k * 0.5, 0.4, k % 2 ? root + c.n : root, vel * (k % 2 ? 0.75 : 0.95));
            } else if (g == "bossa") {
                add(out, t0, 1.4, root, vel);
                add(out, t0 + 1.5, 0.45, fifth, vel * 0.8);
                add(out, t0 + 2.0, 1.4, fifth, vel * 0.9);
                add(out, t0 + 3.5, 0.45, root, vel * 0.8);
            } else if (g == "country" || g == "keroncong") {
                if (g == "country") { // boom-chick: root and fifth on 1 and 3
                    add(out, t0, 0.9, root, vel);
                    add(out, t0 + 2.0, 0.9, fifth - c.n, vel * 0.9);
                } else { // the cello's plucked keroncong figure
                    for (double t : {0.5, 1.0, 1.75, 2.5, 3.0, 3.75}) add(out, t0 + t, 0.3, (t == 1.0 || t == 3.0) ? fifth - c.n : root, vel * 0.85);
                }
            } else if (g == "bhangra") {
                add(out, t0, 0.7, root, vel);
                add(out, t0 + 0.75, 0.25, root, vel * 0.7);
                add(out, t0 + 1.5, 0.45, root + c.n, vel * 0.8);
                add(out, t0 + 2.0, 0.7, fifth, vel * 0.9);
                add(out, t0 + 3.0, 0.9, root, vel * 0.85);
            } else if (g == "edm" || g == "house") {
                if (s.name == "Break") { add(out, t0, 4.0, root, vel * 0.7); continue; }
                for (int k = 0; k < 4; ++k) add(out, t0 + k + 0.5, 0.45, root, vel);
                if (s.name == "Drop") for (int k = 0; k < 4; ++k) add(out, t0 + k + 0.75, 0.2, root, vel * 0.6);
            } else if (g == "funk") {
                const char* p = "x..x..x.o.x..x.o";
                for (int st = 0; st < 16; ++st) {
                    if (p[st] == 'x') add(out, t0 + st * 0.25, 0.22, st == 10 ? fifth : root, vel * (st == 0 ? 1.0 : 0.8));
                    if (p[st] == 'o') add(out, t0 + st * 0.25, 0.15, root + c.n, vel * 0.9);
                }
            } else if (g == "ballad" || g == "cinematic" || g == "shoegaze" || e < 0.45) {
                add(out, t0, 2.0, root, vel);
                add(out, t0 + 2.0, 2.0, r.chance(0.5) ? fifth : root, vel * 0.85);
            } else if (g == "dangdut" || g == "campursari") {
                add(out, t0, 0.9, root, vel);
                add(out, t0 + 1.5, 0.45, fifth, vel * 0.8);
                add(out, t0 + 2.0, 0.9, root, vel);
                add(out, t0 + 3.5, 0.45, root + c.n, vel * 0.8);
            } else if (g == "lofi") {
                add(out, t0, 1.4, root, vel);
                add(out, t0 + 1.75, 0.5, root, vel * 0.7);
                add(out, t0 + 2.5, 1.2, fifth, vel * 0.8);
            } else if (g == "maqam") {
                add(out, t0, 0.9, root, vel);
                add(out, t0 + 2.0, 0.9, root, vel * 0.85);
            } else { // pop, rock: driving eighths with a walk into the next chord
                for (int k = 0; k < 8; ++k) {
                    int d = root;
                    if (k == 7 && c.req.complexity > 0.4 && next != root) d = next > root ? next - 1 : next + 1;
                    else if (g == "pop" && k == 6 && c.req.complexity > 0.5) d = root + c.n;
                    add(out, t0 + k * 0.5, 0.45, d, vel * (k % 2 == 0 ? 1.0 : 0.8));
                }
            }
        }
    }
}

// Chords: piano, organ, electric piano, guitar, pad, pluck arpeggios.
void chordPlayer(const Ctx& c, Rng& r, const std::string& partRole, Notes& out)
{
    const std::string& g = c.genre.info.id;
    const std::string role = partRole == "guitar2" ? "guitar" : partRole; // the second guitar doubles the first
    const int center = role == "pad" ? c.n / 2 : c.n + 1;
    for (size_t si = 0; si < c.sections.size(); ++si) {
        const Section& s = c.sections[si];
        const double e = sectionEnergy(c, si);
        const double vel = 0.45 + 0.4 * e;
        const int bars = static_cast<int>(s.length / 4);
        if (role == "guitar" && (s.name == "Intro" || s.name == "Bridge") && !guitarsAlways(g)) continue;
        if (role == "guitar" && g == "alternative" && e < 0.85) continue; // the clean guitar has the verses
        if (role == "pluck" && g == "alternative" && e >= 0.85) continue;
        if (role == "pluck" && (g == "edm" || g == "techno" || g == "synthwave") && (s.name == "Intro" || s.name == "Break")) continue;
        if (role == "pad" && !padsAlways(g) && e < 0.5 && s.name != "Intro" && s.name != "Outro") continue;
        if (role == "trem" && e < 0.45) continue;
        for (int bar = 0; bar < bars; ++bar) {
            const double t0 = s.start + bar * 4.0;
            const int root = wrap(chordAt(c, t0), c.n);
            const auto v = voice(c, chordTones(c, root, ((sevenths(g) || g == "jazz") && role != "pad") || (g == "funk" && role == "keys")), center);
            if (role == "tap") { // tapped arpeggio in groups of three against the beat, two octaves of the chord
                const std::vector<int> cell{v[0] + c.n, v[1] + c.n, v[2] + c.n, v[0] + 2 * c.n, v[2] + c.n, v[1] + c.n};
                for (int st = 0; st < 16; ++st) {
                    if (e < 0.7 && st % 2 == 1) continue;
                    add(out, t0 + st * 0.25, 0.22, cell[static_cast<size_t>((bar * 16 + st) % 6)], vel * (st % 3 == 0 ? 0.95 : 0.7));
                }
                continue;
            }
            if (role == "trem") { // tremolo picking on the top of the chord, swelling to the climax
                const int top = v.back() + c.n;
                for (int st = 0; st < 16; ++st)
                    add(out, t0 + st * 0.25, 0.22, st < 8 ? top : (bar % 2 ? top - 1 : top + 1), vel * (0.6 + 0.4 * st / 16.0));
                continue;
            }
            if (role == "pad") {
                const double len = g == "ambient" ? 8.0 : 4.0;
                if (g == "ambient" && bar % 2 == 1) continue;
                for (int d : v) add(out, t0, len - 0.05, d, vel * 0.8);
                if (g != "ambient") add(out, t0, 3.95, root - c.n, vel * 0.5);
            } else if (role == "pluck" && g == "techno") { // a short stab on the off-beats
                for (int k = 0; k < 4; ++k)
                    if (k % 2 == 1 || r.chance(0.4 * e)) for (int d : v) add(out, t0 + k + 0.5, 0.15, d, vel * 0.75);
            } else if (role == "pluck" && g == "trap") { // dark bells: a sparse four-note figure
                const int fig[4] = {v[2] + c.n, v[1] + c.n, v[0] + c.n, v[1] + c.n};
                for (int k = 0; k < 4; ++k) add(out, t0 + k * 0.75, 0.6, fig[k], vel * 0.7);
            } else if (role == "pluck" && g == "keroncong") { // fingerpicked runs between the chords
                for (int k = 0; k < 8; ++k) if (r.chance(0.6)) add(out, t0 + k * 0.5, 0.45, v[static_cast<size_t>(k) % v.size()] - (k % 4 == 0 ? c.n : 0), vel * 0.7);
            } else if (role == "pluck") {
                // Arpeggio: chord tones up and down (kalimba and kacapi more sparse).
                const double step = (g == "edm" || g == "synthwave") ? 0.25 : 0.5;
                std::vector<int> arp = v;
                arp.push_back(v.front() + c.n);
                for (int k = 0; k < static_cast<int>(4.0 / step); ++k) {
                    if (g != "edm" && g != "synthwave" && r.chance(0.35 - 0.2 * e)) continue;
                    const size_t i = static_cast<size_t>(k) % (2 * arp.size() - 2);
                    const int d = i < arp.size() ? arp[i] : arp[2 * arp.size() - 2 - i];
                    add(out, t0 + k * step, step * 0.9, d, vel * (k % 4 == 0 ? 1.0 : 0.8));
                }
            } else if (role == "guitar") {
                const int p5 = root + (c.chords7 ? 4 : 3);
                if (g == "metal") { // palm-muted chugs on the low power chord, open on the accents
                    const char* pat = s.name == "Breakdown" ? "x..x..x...x..x.." : (e > 0.85 ? "x.xxx.xxx.xxx.xx" : "x.x.xxx.x.x.xxx.");
                    if (s.name == "Solo" || s.name == "Outro") {
                        for (int d : {root - c.n, p5 - c.n, root}) add(out, t0, 3.9, d, vel);
                    } else {
                        for (int st = 0; st < 16; ++st) {
                            if (pat[st] != 'x') continue;
                            const bool accent = st % 4 == 0;
                            for (int d : {root - 2 * c.n, p5 - 2 * c.n}) add(out, t0 + st * 0.25, accent ? 0.45 : 0.15, d, vel * (accent ? 1.0 : 0.75));
                        }
                    }
                } else if (g == "punk" || (g == "alternative" && e >= 0.85)) { // eighth-note power chords
                    for (int k = 0; k < 8; ++k) for (int d : {root - c.n, p5 - c.n, root}) add(out, t0 + k * 0.5, 0.4, d, vel * (k % 2 ? 0.85 : 1.0));
                } else if (g == "shoegaze") { // the wall: the whole chord held, re-struck every two beats
                    auto chord = v;
                    chord.insert(chord.begin(), root - c.n);
                    chord.push_back(v.front() + c.n);
                    for (double t : {0.0, 2.0}) for (size_t i = 0; i < chord.size(); ++i) add(out, t0 + t + 0.015 * static_cast<double>(i), 1.95, chord[i], vel * 0.8);
                } else if (g == "mathrock") { // stabs on the odd grouping
                    const char* pat = bar % 2 == 0 ? "x..x..x.x..x..x." : "x.x..x..x..x.x..";
                    for (int st = 0; st < 16; ++st) if (pat[st] == 'x') for (int d : v) add(out, t0 + st * 0.25, 0.3, d, vel * 0.8);
                } else if (g == "blues") { // shuffle comp: fifth, then sixth, over the root
                    for (int k = 0; k < 8; ++k) for (int d : {root - c.n, (k / 2) % 2 ? root + (c.chords7 ? 5 : 4) - c.n : p5 - c.n})
                        add(out, t0 + k * 0.5, 0.4, d, vel * (k % 2 ? 0.7 : 0.9));
                } else if (g == "reggae") { // skank on 2 and 4
                    for (double t : {1.0, 3.0}) for (int d : v) add(out, t0 + t, 0.2, d + c.n, vel * 0.85);
                } else if (g == "bossa") { // thumb on 1 and 3, chords on the bossa rhythm
                    add(out, t0, 0.9, root - c.n, vel * 0.8);
                    add(out, t0 + 2.0, 0.9, p5 - c.n, vel * 0.75);
                    const char* pat = bar % 2 == 0 ? "x..x..x...x..x.." : "..x..x..x..x..x.";
                    for (int st = 0; st < 16; ++st) if (pat[st] == 'x') for (int d : v) add(out, t0 + st * 0.25 + 0.005, 0.35, d, vel * 0.6);
                } else if (g == "keroncong") { // cak and cuk: off-beat sixteenths, high and short
                    const char* pat = "..x.x.x...x.x.x.";
                    for (int st = 0; st < 16; ++st) if (pat[st] == 'x') for (int d : v) add(out, t0 + st * 0.25, 0.12, d + c.n, vel * (st % 4 == 2 ? 0.75 : 0.55));
                } else if (g == "rock") { // power chords
                    const int p5 = root + 4;
                    const bool chorus = e > 0.8;
                    if (chorus) for (int d : {root - c.n, p5 - c.n, root}) add(out, t0, 3.9, d, vel);
                    else for (int k = 0; k < 8; ++k) for (int d : {root - c.n, p5 - c.n}) add(out, t0 + k * 0.5, 0.3, d, vel * (k % 2 ? 0.8 : 1.0));
                } else if (g == "funk") { // chicken scratch
                    for (int st = 0; st < 16; ++st) {
                        if (!r.chance(st % 2 ? 0.45 : 0.7)) continue;
                        for (int d : {v[1], v[2]}) add(out, t0 + st * 0.25 + (d == v[2] ? 0.01 : 0.0), 0.1, d + c.n, vel * (st % 4 == 2 ? 1.0 : 0.6));
                    }
                } else { // strummed: down, down, up, up, down, up
                    const double strum[] = {0, 1, 1.5, 2.5, 3, 3.5};
                    for (size_t k = 0; k < 6; ++k) {
                        const bool up = k >= 2 && k != 4;
                        auto chord = v;
                        chord.insert(chord.begin(), root - c.n);
                        for (size_t i = 0; i < chord.size(); ++i) {
                            const size_t j = up ? chord.size() - 1 - i : i;
                            add(out, t0 + strum[k] + 0.012 * static_cast<double>(i), 0.45, chord[j], vel * (up ? 0.65 : 0.85));
                        }
                    }
                }
            } else { // keys
                if (g == "jazz") { // comping: short chords on a few syncopated spots
                    for (double t : {0.0, 0.5, 1.5, 2.0, 2.5, 3.5})
                        if ((t == 1.5 || t == 3.5) ? r.chance(0.7) : r.chance(0.25 + 0.2 * c.req.complexity))
                            for (int d : v) add(out, t0 + t, t == 0.0 ? 1.4 : 0.4, d, vel * 0.65);
                } else if (g == "house") { // piano stabs
                    for (int st : {0, 3, 6, 10, 13}) for (int d : v) add(out, t0 + st * 0.25, 0.3, d + c.n, vel * (st == 0 ? 0.85 : 0.7));
                } else if (g == "hiphop") { // a loop: chord on 1, a short hit on the and of 2, a pickup
                    for (int d : v) add(out, t0, 1.4, d, vel * 0.75);
                    for (int d : v) add(out, t0 + 1.5, 0.4, d, vel * 0.6);
                    add(out, t0 + 3.5, 0.45, v.back() + 1, vel * 0.55);
                } else if (g == "rnb") {
                    for (int d : v) add(out, t0, 2.4, d, vel * 0.7);
                    for (int d : v) add(out, t0 + 2.75, 1.1, d, vel * 0.6);
                } else if (g == "reggae") { // organ bubble
                    for (int k = 0; k < 4; ++k) { for (int d : v) add(out, t0 + k + 0.5, 0.2, d, vel * 0.6); add(out, t0 + k + 0.75, 0.15, v.front() + c.n, vel * 0.45); }
                } else if (g == "blues") { // organ pad with a swell
                    for (int d : v) add(out, t0, 3.95, d, vel * 0.5);
                } else if (g == "campursari") { // keyboard stabs on the off-beats
                    for (int k = 0; k < 4; ++k) for (int d : v) add(out, t0 + k + 0.5, 0.3, d, vel * 0.7);
                } else if (g == "cinematic") { // ostinato in eighths
                    const int fig[4] = {v[0], v[1], v[2], v[1]};
                    if (e < 0.35 && bar % 2) continue;
                    for (int k = 0; k < 8; ++k) add(out, t0 + k * 0.5, 0.45, fig[k % 4], vel * (k % 4 == 0 ? 0.9 : 0.65));
                } else if (g == "ballad") { // arpeggios in eighths
                    std::vector<int> arp{root - c.n, v[0], v[1], v[2], v[0] + c.n, v[2], v[1], v[0]};
                    for (int k = 0; k < 8; ++k) add(out, t0 + k * 0.5, 0.9, arp[static_cast<size_t>(k)], vel * (k == 0 ? 1.0 : 0.75));
                } else if (g == "dangdut") { // off-beat stabs
                    for (int k = 0; k < 4; ++k) for (int d : v) add(out, t0 + k + 0.5, 0.3, d, vel * 0.8);
                } else if (g == "funk") {
                    for (double t : {0.75, 1.5, 2.75, 3.5}) for (int d : v) add(out, t0 + t, 0.2, d, vel * 0.8);
                } else if (g == "lofi") {
                    for (int d : v) add(out, t0, 1.9, d, vel * 0.75);
                    for (int d : v) add(out, t0 + 2.5, 1.4, d, vel * 0.65);
                } else if (g == "rock") { // organ holds the chord
                    for (int d : v) add(out, t0, 3.95, d, vel * 0.6);
                } else { // pop piano: 1, "and" of 2, 4
                    add(out, t0, 1.4, root - c.n, vel);
                    for (double t : {0.0, 1.5, 3.0}) for (int d : v) add(out, t0 + t, t == 1.5 ? 1.4 : 0.95, d, vel * (t == 0.0 ? 0.9 : 0.7));
                }
            }
        }
    }
}

// A melody: motifs that repeat (the same section name sings the same tune), stepwise
// with leaps to chord tones, phrases ending on a chord tone. lowerBy: harmony below.
Notes melodyFor(const Ctx& c, const std::string& role, int variation)
{
    Notes out;
    const std::string& g = c.genre.info.id;
    std::map<std::string, Notes> bySection; // the tune of a section name, from beat 0
    for (size_t si = 0; si < c.sections.size(); ++si) {
        const Section& s = c.sections[si];
        const double e = sectionEnergy(c, si);
        const bool quiet = s.name == "Intro" || s.name == "Outro" || s.name == "Opening" || s.name == "Fade" || s.name == "Break"
                           || s.name == "Build" || s.name == "Buka" || s.name == "Pangkat" || s.name == "Breakdown"
                           || s.name == "Suwuk" || s.name == "Panutup" || s.name == "Kendang" || s.name == "Rise";
        if (quiet && g != "raga" && g != "maqam") continue;
        if ((g == "hiphop" || g == "trap") && s.name != "Hook") continue; // the verses are for the rapper
        if (g == "cinematic" && e < 0.5) continue;
        auto it = bySection.find(s.name);
        if (it == bySection.end()) {
            Rng r(hashOf(role + ":" + s.name + ":" + std::to_string(variation), c.req.seed));
            Notes tune;
            const bool chorus = e > 0.85;
            const int base = c.n + (chorus ? 2 : 0); // a register up for the chorus
            int pitch = base;
            const int bars = static_cast<int>(s.length / 4);
            // A two-bar rhythm motif reused through the section, varied at the end of each phrase.
            std::vector<std::pair<double, double>> motif; // start, length within two bars
            const double grid = (c.req.complexity > 0.6 || g == "funk" || g == "mathrock" || (g == "metal" && s.name == "Solo")
                                 || (g == "blues" && s.name == "Solo")) ? 0.25 : 0.5;
            const bool slow = g == "raga" && (s.name == "Alap" || s.name == "Jor");
            const bool fast = g == "raga" && s.name == "Jhala";
            double t = 0;
            while (t < 7.0) {
                const double u = r.uni();
                double len = u < 0.55 ? 0.5 : (u < 0.8 ? 1.0 : (u < 0.92 ? 1.5 : 0.25));
                if (grid < 0.5 && r.chance(0.35)) len = 0.25;
                if (slow) len = 1.0 + r.pick(3);
                if (fast) len = 0.25;
                if (std::fabs(t - 3.5) < 0.3 && r.chance(0.6 - 0.3 * e)) { t = 4.0; continue; } // a breath in the middle
                motif.push_back({t, std::min(len, 8.0 - t)});
                t += len;
            }
            for (int phrase = 0; phrase * 2 < bars; ++phrase) {
                const double p0 = phrase * 8.0;
                const bool answer = phrase % 2 == 1;
                for (size_t k = 0; k < motif.size(); ++k) {
                    const double at = p0 + motif[k].first;
                    if (at >= s.length - 0.01) break;
                    const double beatAbs = s.start + at;
                    const auto tones = chordTones(c, wrap(chordAt(c, beatAbs), c.n));
                    const bool strong = std::fmod(at, 2.0) < 1e-6;
                    const bool phraseEnd = k + 1 == motif.size();
                    if (strong || phraseEnd) {
                        // Nearest chord tone (the end of an answer resolves to the root).
                        int best = pitch, dist = 99;
                        for (int tn : tones)
                            for (int o = -1; o <= 2; ++o) {
                                const int cand = tn + o * c.n;
                                if (answer && phraseEnd && wrap(cand, c.n) != wrap(tones[0], c.n)) continue;
                                if (std::abs(cand - pitch) < dist) { dist = std::abs(cand - pitch); best = cand; }
                            }
                        pitch = best;
                    } else {
                        const int stepSize = r.chance(0.15 + 0.2 * c.req.complexity) ? 2 : 1;
                        const int dir = pitch > base + 3 ? -1 : (pitch < base - 3 ? 1 : (r.chance(0.5) ? 1 : -1));
                        pitch += dir * stepSize;
                    }
                    const double len = phraseEnd ? std::min(motif[k].second + 0.5, s.length - at) : motif[k].second * 0.95;
                    add(tune, at, len, pitch, 0.65 + 0.3 * e + (strong ? 0.05 : 0.0));
                }
                if (answer || phrase + 1 == bars / 2) {
                    // Next phrase pair: a slightly different motif tail.
                    if (motif.size() > 2) motif.back().second = std::max(grid, motif.back().second);
                }
            }
            it = bySection.emplace(s.name, std::move(tune)).first;
        }
        for (Note x : it->second) {
            if (x.start >= s.length) continue;
            x.start += s.start;
            x.length = std::min(x.length, s.end() - x.start);
            out.push_back(x);
        }
    }
    return out;
}

// The core melody of a gamelan piece: one note per beat, gatra of four ending on a seleh.
Notes balungan(const Ctx& c, int variation)
{
    Notes out;
    std::map<std::string, Notes> bySection;
    const int n = c.n;
    for (const Section& s : c.sections) {
        auto it = bySection.find(s.name);
        if (it == bySection.end()) {
            Rng r(hashOf("balungan:" + s.name + ":" + std::to_string(variation), c.req.seed));
            Notes tune;
            const int beats = static_cast<int>(s.length);
            int pitch = n / 2;
            for (int gatra = 0; gatra * 4 < beats; ++gatra) {
                // The seleh: the gong tone (0) at the end of each gongan, others in between.
                const bool gongEnd = (gatra + 1) % 4 == 0 || (gatra + 1) * 4 >= beats;
                const int seleh = gongEnd ? (s.name == "Buka" || s.name == "Pangkat" ? 0 : (gatra % 8 == 7 ? 0 : n - 1 - (gatra % 2)))
                                          : wrap(r.pick(n), n);
                for (int k = 0; k < 4 && gatra * 4 + k < beats; ++k) {
                    int d;
                    if (k == 3) d = seleh;
                    else {
                        const int toward = seleh > pitch ? 1 : (seleh < pitch ? -1 : (r.chance(0.5) ? 1 : -1));
                        d = pitch + toward * (r.chance(0.25) ? 2 : 1);
                        d = std::clamp(d, -1, n + 1);
                    }
                    if (gongEnd && k == 3) d = wrap(seleh, n);
                    pitch = d;
                    add(tune, gatra * 4.0 + k, 1.0, d, 0.8 + (k == 3 ? 0.1 : 0.0));
                }
            }
            if (s.name == "Gongan B" || s.name == "Lagu B" || s.name == "Angsel")
                for (auto& x : tune) x.degree = std::min(x.degree + 1, n + 1); // the second melody sits higher
            if (!tune.empty()) tune.back().degree = 0; // every section ends on the gong tone
            it = bySection.emplace(s.name, std::move(tune)).first;
        }
        for (Note x : it->second) {
            if (x.start >= s.length) continue;
            x.start += s.start;
            out.push_back(x);
        }
    }
    return out;
}

void applySwing(Notes& notes, double swing)
{
    if (swing <= 0.001) return;
    for (auto& x : notes) {
        const double f8 = std::fmod(x.start, 1.0);
        if (std::fabs(f8 - 0.5) < 1e-6) x.start += swing * 0.16;
        else if (std::fabs(f8 - 0.25) < 1e-6 || std::fabs(f8 - 0.75) < 1e-6) x.start += swing * 0.08;
    }
}

void humanize(Notes& notes, Rng& r, double amount)
{
    for (auto& x : notes) x.velocity = std::clamp(x.velocity + (r.uni() - 0.5) * amount, 0.05, 1.0);
}

int variationOf(const ComposeRequest& req, const std::string& role, const Json* vars)
{
    (void)req;
    return vars ? (*vars)[role].integer(0) : 0;
}

Json requestToJson(const ComposeRequest& r, const Json& vars)
{
    Json j = Json::object();
    j.set("prompt", r.prompt);
    j.set("genre", r.genre);
    j.set("mood", r.mood);
    j.set("bpm", r.bpm);
    j.set("key", r.key);
    j.set("scale", r.scale);
    j.set("bars", r.bars);
    j.set("energy", r.energy);
    j.set("complexity", r.complexity);
    j.set("swing", r.swing);
    Json lead = Json::array();
    for (const auto& l : r.lead) lead.push(Json(l));
    j.set("lead", std::move(lead));
    j.set("seed", static_cast<double>(r.seed));
    j.set("var", vars.isObject() ? vars : Json::object());
    return j;
}

Arrangement composeWith(const ComposeRequest& request, const std::vector<std::string>& skipRoles, const Json* vars)
{
    const GenreDef& gd = genreDef(request.genre);
    ComposeRequest req = request;
    Arrangement a;
    const bool sad = req.mood == "Sad" || req.mood == "Dark";
    a.bpm = req.bpm > 0 ? std::clamp(req.bpm, 40.0, 240.0) : gd.info.bpm * (req.mood == "Calm" ? 0.9 : (req.mood == "Energetic" ? 1.08 : 1.0));
    a.bpm = std::round(a.bpm);
    a.key = req.key >= 0 ? req.key % 12 : (gd.info.id == "raga" ? 2 : 0);
    a.scale = !req.scale.empty() && findTuning(req.scale) ? req.scale : (sad ? gd.info.sadScale : gd.info.scale);
    a.bars = req.bars > 0 ? std::clamp(req.bars, 4, 512) : gd.info.bars;
    const Tuning* tuning = findTuning(a.scale);
    Ctx c(req, gd);
    c.n = tuning ? std::max(1, tuning->notesPerOctave()) : 7;
    c.chords7 = c.n == 7;
    c.swing = req.swing > 0 ? req.swing : gd.swing;
    c.bars = a.bars;
    buildForm(c, sad);
    a.sections = c.sections;

    auto skip = [&](const std::string& role) { return std::find(skipRoles.begin(), skipRoles.end(), role) != skipRoles.end(); };
    auto makeTrack = [&](const PartDef& p, const std::string& role, const std::string& inst, const std::string& name, Notes notes) {
        Track t;
        t.kind = Track::Kind::Instrument;
        t.name = name;
        t.instrument = inst;
        t.volume = p.volume;
        t.pan = p.pan;
        t.color = p.color;
        t.reverbSend = role == "drums" || role == "bass" ? 0.08 : 0.22;
        if (const Instrument* ins = findInstrument(inst)) {
            t.ampRig = ins->ampRig;
            t.effects = defaultChainFor(*ins);
        }
        if (p.fx && inst == p.instrument) { // the genre's sound ("Modern Metal", "Fuzz Solo+Ambient Wash"...)
            std::vector<FxSlot> chain;
            std::string names = p.fx;
            size_t from = 0;
            while (from <= names.size()) {
                const size_t plus = names.find('+', from);
                const std::string one = names.substr(from, plus == std::string::npos ? std::string::npos : plus - from);
                for (const auto& pr : fxPresets())
                    if (pr.name == one) chain.insert(chain.end(), pr.chain.begin(), pr.chain.end());
                if (plus == std::string::npos) break;
                from = plus + 1;
            }
            if (!chain.empty()) t.effects = std::move(chain);
        }
        const std::string& gid = gd.info.id;
        if ((gid == "shoegaze" || gid == "postrock" || gid == "cinematic") && role != "drums" && role != "bass") t.reverbSend = 0.45;
        Rng hr(hashOf("human:" + role, req.seed));
        humanize(notes, hr, role == "drums" || role == "perc" ? 0.12 : 0.08);
        applySwing(notes, c.swing);
        const double songEnd = a.bars * 4.0;
        notes.erase(std::remove_if(notes.begin(), notes.end(), [&](const Note& x) { return x.start >= songEnd - 0.01; }), notes.end());
        for (auto& x : notes) x.length = std::min(x.length, songEnd - x.start);
        std::sort(notes.begin(), notes.end(), [](const Note& x, const Note& y) { return x.start < y.start; });
        t.notes = std::move(notes);
        Json ai = Json::object();
        ai.set("role", role);
        ai.set("var", variationOf(req, role, vars));
        t.extra.set("ai", std::move(ai));
        a.tracks.push_back(std::move(t));
    };

    // The lead instruments from the prompt.
    std::string leadInst, lead2Inst;
    for (const auto& l : req.lead) {
        if (!findInstrument(l)) continue;
        const Instrument* ins = findInstrument(l);
        if (ins->engine == SoundEngine::Drums) continue;
        if (leadInst.empty()) leadInst = l;
        else if (lead2Inst.empty() && l != leadInst) lead2Inst = l;
    }

    Notes bal;
    for (const PartDef& p : gd.parts) {
        const std::string role = p.role;
        if (skip(role)) continue;
        const int var = variationOf(req, role, vars);
        Rng r(hashOf("part:" + role + ":" + std::to_string(var), req.seed));
        std::string inst = p.instrument;
        std::string name = p.name;
        if (role == "lead" && !leadInst.empty()) { inst = leadInst; name = findInstrument(inst)->name; }
        if (role == "lead2" && !lead2Inst.empty()) { inst = lead2Inst; name = findInstrument(inst)->name; }
        Notes notes;
        if (role == "drums") drummer(c, r, notes);
        else if (role == "perc") percussionist(c, r, notes);
        else if (role == "bass") bassist(c, r, notes);
        else if (role == "keys" || role == "pad" || role == "guitar" || role == "guitar2" || role == "pluck" || role == "tap" || role == "trem") {
            if (gd.info.id == "maqam" && role == "pad") { // ney: long tones of the melody's frame
                for (const auto& s : c.sections)
                    if (s.name != "Taqsim")
                        for (double t = s.start; t < s.end() - 0.01; t += 8.0) add(notes, t, std::min(7.5, s.end() - t), wrap(chordAt(c, t), c.n) + c.n, 0.55);
            } else chordPlayer(c, r, role, notes);
        } else if (role == "brass" && gd.info.id == "cinematic") { // horn swells in the loud sections
            for (size_t si = 0; si < c.sections.size(); ++si) {
                const auto& s = c.sections[si];
                if (sectionEnergy(c, si) < 0.6) continue;
                for (double t = s.start; t < s.end() - 0.01; t += 4.0)
                    for (int d : voice(c, chordTones(c, wrap(chordAt(c, t), c.n)), c.n / 2)) add(notes, t, 3.9, d, 0.5 + 0.4 * sectionEnergy(c, si));
            }
        } else if (role == "brass") {
            for (const auto& s : c.sections)
                if (s.name == "Chorus")
                    for (double t = s.start; t < s.end(); t += 4.0)
                        for (int d : voice(c, chordTones(c, wrap(chordAt(c, t), c.n)), c.n + 2))
                            for (double at : {1.5, 3.25}) add(notes, t + at, 0.3, d, 0.85);
        } else if (role == "lead") notes = melodyFor(c, "lead", var);
        else if (role == "lead2") {
            if (gd.info.id == "maqam") { // qanun: the oud's tune an octave up, in the themes
                notes = melodyFor(c, "lead", variationOf(req, "lead", vars));
                for (auto& x : notes) x.degree += c.n;
            } else {
                notes = melodyFor(c, "lead", variationOf(req, "lead", vars)); // a third below, in the loud sections only
                Notes kept;
                for (auto x : notes) {
                    size_t si = 0;
                    while (si + 1 < c.sections.size() && x.start >= c.sections[si].end()) ++si;
                    if (sectionEnergy(c, si) < 0.7) continue;
                    x.degree -= 2;
                    x.velocity *= 0.8;
                    kept.push_back(x);
                }
                notes = std::move(kept);
            }
        } else if (role == "drone") {
            for (double t = 0; t < a.bars * 4.0 - 0.01; t += 8.0)
                for (int d : {0, c.chords7 ? 4 : 3, c.n}) add(notes, t, std::min(8.0, a.bars * 4.0 - t) - 0.02, d - c.n, 0.6);
        } else if (role == "fx") {
            for (double t = 0; t < a.bars * 4.0 - 0.01; t += 16.0) add(notes, t, 8.0, r.chance(0.5) ? 0 : c.n / 2, 0.6);
        } else if (role == "balungan") {
            bal = balungan(c, var);
            notes = bal;
        } else if (role.rfind("ens:", 0) == 0) {
            if (bal.empty()) bal = balungan(c, variationOf(req, "balungan", vars));
            const std::string styleName = role.substr(4);
            EnsembleStyle style = EnsembleStyle::Peking;
            if (styleName == "Bonang") style = EnsembleStyle::Bonang;
            else if (styleName == "Kotekan") style = EnsembleStyle::Kotekan;
            else if (styleName == "Colotomy") style = EnsembleStyle::Colotomy;
            else if (styleName == "Imbal") style = EnsembleStyle::Imbal;
            // Section by section, so every gongan starts its own cycle.
            std::vector<EnsemblePart> parts;
            for (const auto& sec : c.sections) {
                Notes slice;
                for (Note x : bal) if (x.start >= sec.start - 1e-9 && x.start < sec.end() - 1e-9) { x.start -= sec.start; slice.push_back(x); }
                auto got = generateEnsemble(slice, style, c.n);
                if (parts.empty()) { parts = got; for (auto& pp : parts) pp.notes.clear(); }
                for (size_t i = 0; i < got.size() && i < parts.size(); ++i)
                    for (Note x : got[i].notes) { x.start += sec.start; parts[i].notes.push_back(x); }
            }
            int k = 0;
            for (auto& part : parts) {
                PartDef pd = p;
                pd.pan = part.pan;
                const std::string partRole = role + (k++ ? ":" + std::to_string(k) : "");
                if (skip(partRole) || part.notes.empty()) continue;
                makeTrack(pd, partRole, part.instrument, part.name, std::move(part.notes));
            }
            continue;
        }
        // Melody instruments in the gamelan: suling plays long, ornamented notes of the balungan.
        if (role == "lead" && (gd.info.id == "gamelan_jawa" || gd.info.id == "degung")) {
            notes.clear();
            if (bal.empty()) bal = balungan(c, variationOf(req, "balungan", vars));
            for (size_t i = 3; i < bal.size(); i += 4) {
                if (!r.chance(0.55 + 0.3 * req.energy)) continue;
                const Note& seleh = bal[i];
                add(notes, seleh.start - 1.5, 0.5, seleh.degree + c.n + 1, 0.55);
                add(notes, seleh.start - 1.0, 2.8, seleh.degree + c.n, 0.65);
            }
        }
        if (role == "pluck" && gd.info.id == "degung" && !bal.empty()) { // kacapi: the balungan in running eighths
            notes.clear();
            for (const auto& b : bal) {
                add(notes, b.start, 0.45, b.degree, 0.6);
                add(notes, b.start + 0.5, 0.45, b.degree + (r.chance(0.5) ? c.n : 1), 0.45);
            }
        }
        if (notes.empty()) continue;
        makeTrack(p, role, inst, name, std::move(notes));
    }
    return a;
}

std::string lower(std::string s)
{
    for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

bool hasWord(const std::string& text, const std::string& word)
{
    size_t at = 0;
    while ((at = text.find(word, at)) != std::string::npos) {
        const bool startOk = at == 0 || !std::isalnum(static_cast<unsigned char>(text[at - 1]));
        const size_t e = at + word.size();
        const bool endOk = e >= text.size() || !std::isalnum(static_cast<unsigned char>(text[e]));
        if (startOk && endOk) return true;
        at = e;
    }
    return false;
}

// The number written right before or after `unit` ("140 bpm", "bpm 140", "32 bars").
int numberNear(const std::string& text, const std::vector<std::string>& units)
{
    for (const auto& u : units) {
        size_t at = 0;
        while ((at = text.find(u, at)) != std::string::npos) {
            // before
            size_t i = at;
            while (i > 0 && text[i - 1] == ' ') --i;
            size_t j = i;
            while (j > 0 && std::isdigit(static_cast<unsigned char>(text[j - 1]))) --j;
            if (j < i) return std::stoi(text.substr(j, i - j));
            // after
            size_t k = at + u.size();
            while (k < text.size() && (text[k] == ' ' || text[k] == ':' || text[k] == '=')) ++k;
            size_t m = k;
            while (m < text.size() && std::isdigit(static_cast<unsigned char>(text[m]))) ++m;
            if (m > k) return std::stoi(text.substr(k, m - k));
            at += u.size();
        }
    }
    return -1;
}

} // namespace

const std::vector<ComposerGenre>& composerGenres()
{
    static const std::vector<ComposerGenre> v = [] {
        std::vector<ComposerGenre> out;
        for (const auto& g : genres()) out.push_back(g.info);
        return out;
    }();
    return v;
}

const ComposerGenre* findComposerGenre(std::string_view id) noexcept
{
    for (const auto& g : composerGenres()) if (g.id == id) return &g;
    return nullptr;
}

const std::vector<std::string>& composerMoods()
{
    static const std::vector<std::string> m{"Happy", "Sad", "Calm", "Energetic", "Dark", "Romantic"};
    return m;
}

ComposeRequest parsePrompt(const std::string& text, const ComposeRequest& base)
{
    ComposeRequest r = base;
    r.prompt = text;
    const std::string t = lower(text);
    struct Kw { const char* word; const char* genre; };
    static const Kw genreWords[] = {
        // Most specific first: "lofi hip hop" is lo-fi, "math rock" is not rock.
        {"campursari", "campursari"}, {"jaipong", "jaipong"}, {"jaipongan", "jaipong"}, {"joged", "joged"}, {"bumbung", "joged"},
        {"rindik", "joged"}, {"keroncong", "keroncong"}, {"kroncong", "keroncong"}, {"koplo", "dangdut"}, {"dangdut", "dangdut"},
        {"kotekan", "gamelan_bali"}, {"kebyar", "gamelan_bali"}, {"bali", "gamelan_bali"}, {"balinese", "gamelan_bali"},
        {"degung", "degung"}, {"sunda", "degung"}, {"sundanese", "degung"}, {"lancaran", "gamelan_jawa"}, {"gamelan", "gamelan_jawa"},
        {"jawa", "gamelan_jawa"}, {"javanese", "gamelan_jawa"}, {"bollywood", "bollywood"}, {"filmi", "bollywood"},
        {"bhangra", "bhangra"}, {"punjabi", "bhangra"}, {"raga", "raga"}, {"hindustani", "raga"}, {"india", "raga"}, {"indian", "raga"},
        {"maqam", "maqam"}, {"arab", "maqam"}, {"arabic", "maqam"}, {"gambus", "maqam"}, {"timur tengah", "maqam"},
        {"middle eastern", "maqam"}, {"lofi", "lofi"}, {"lo-fi", "lofi"}, {"trap", "trap"}, {"boom bap", "hiphop"},
        {"hip hop", "hiphop"}, {"hip-hop", "hiphop"}, {"hiphop", "hiphop"}, {"rap", "hiphop"}, {"r&b", "rnb"}, {"rnb", "rnb"},
        {"neo soul", "rnb"}, {"soul", "rnb"}, {"jazz", "jazz"}, {"bossa nova", "bossa"}, {"bossa", "bossa"},
        {"samba", "bossa"}, {"blues", "blues"}, {"reggae", "reggae"}, {"ska", "reggae"}, {"funk", "funk"}, {"funky", "funk"},
        {"disco", "funk"}, {"drum and bass", "dnb"}, {"drum n bass", "dnb"}, {"drum & bass", "dnb"}, {"dnb", "dnb"},
        {"jungle", "dnb"}, {"synthwave", "synthwave"}, {"retrowave", "synthwave"}, {"80s", "synthwave"}, {"techno", "techno"},
        {"house", "house"}, {"deep house", "house"}, {"edm", "edm"}, {"electronic", "edm"}, {"elektronik", "edm"}, {"dance", "edm"},
        {"cinematic", "cinematic"}, {"film score", "cinematic"}, {"orchestral", "cinematic"}, {"orkestra", "cinematic"},
        {"soundtrack", "cinematic"}, {"ambient", "ambient"}, {"ambience", "ambient"},
        {"meditation", "ambient"}, {"meditasi", "ambient"}, {"math rock", "mathrock"}, {"mathrock", "mathrock"},
        {"math-rock", "mathrock"}, {"post rock", "postrock"}, {"post-rock", "postrock"}, {"postrock", "postrock"},
        {"shoegaze", "shoegaze"}, {"dream pop", "shoegaze"}, {"alternative", "alternative"}, {"alternatif", "alternative"},
        {"alt rock", "alternative"}, {"grunge", "alternative"}, {"indie", "alternative"}, {"punk", "punk"},
        {"heavy metal", "metal"}, {"metal", "metal"}, {"metalcore", "metal"}, {"djent", "metal"}, {"meral", "metal"},
        {"country", "country"}, {"folk", "country"}, {"epic", "cinematic"}, {"ballad", "ballad"}, {"balada", "ballad"}, {"rock", "rock"}, {"pop", "pop"}};
    for (const auto& k : genreWords) if (hasWord(t, k.word)) { r.genre = k.genre; break; }
    struct Mw { const char* word; const char* mood; };
    static const Mw moodWords[] = {{"sad", "Sad"}, {"sedih", "Sad"}, {"galau", "Sad"}, {"melancholy", "Sad"}, {"melankolis", "Sad"},
                                   {"dark", "Dark"}, {"gelap", "Dark"}, {"seram", "Dark"}, {"horror", "Dark"}, {"romantic", "Romantic"},
                                   {"romantis", "Romantic"}, {"cinta", "Romantic"}, {"love", "Romantic"}, {"calm", "Calm"}, {"santai", "Calm"},
                                   {"tenang", "Calm"}, {"relaxed", "Calm"}, {"chill", "Calm"}, {"energetic", "Energetic"}, {"semangat", "Energetic"},
                                   {"enerjik", "Energetic"}, {"hype", "Energetic"}, {"happy", "Happy"}, {"senang", "Happy"}, {"ceria", "Happy"},
                                   {"gembira", "Happy"}, {"bahagia", "Happy"}, {"cheerful", "Happy"}};
    for (const auto& m : moodWords) if (hasWord(t, m.word)) { r.mood = m.mood; break; }
    if (r.mood == "Energetic") r.energy = std::max(r.energy, 0.8);
    if (r.mood == "Calm") r.energy = std::min(r.energy, 0.45);
    const int bpm = numberNear(t, {"bpm"});
    if (bpm >= 40 && bpm <= 240) r.bpm = bpm;
    const int bars = numberNear(t, {"bars", "bar", "birama"});
    if (bars >= 4 && bars <= 512) r.bars = bars;
    const int minutes = numberNear(t, {"minutes", "minute", "menit"});
    if (minutes > 0 && minutes <= 15) {
        const double tempo = r.bpm > 0 ? r.bpm : (findComposerGenre(r.genre) ? findComposerGenre(r.genre)->bpm : 110.0);
        r.bars = std::clamp(static_cast<int>(std::lround(minutes * tempo / 4.0)), 4, 512);
    }
    // Scales by name.
    struct Sw { const char* word; const char* scale; };
    static const Sw scaleWords[] = {{"pelog", "pelog"}, {"slendro", "slendro"}, {"selisir", "selisir"}, {"hijaz", "hijaz"},
                                    {"rast", "rast"}, {"yaman", "yaman"}, {"bhairav", "bhairav"}, {"hirajoshi", "hirajoshi"},
                                    {"dorian", "dorian"}, {"pentatonic", "penta"}, {"pentatonik", "penta"}, {"harmonic minor", "harmonic"}};
    for (const auto& s : scaleWords) if (hasWord(t, s.word)) { r.scale = s.scale; break; }
    // Key: a capital note name next to a key word or a major/minor word ("A minor", "key of D", "nada dasar G").
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    static const char* flats[] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
    std::vector<std::string> words;
    {
        std::string w;
        for (char ch : text + " ") {
            if (std::isalnum(static_cast<unsigned char>(ch)) || ch == '#') w += ch;
            else { if (!w.empty()) words.push_back(w); w.clear(); }
        }
    }
    for (size_t i = 0; i < words.size(); ++i) {
        int k = -1;
        for (int n = 0; n < 12; ++n) if (words[i] == names[n] || words[i] == flats[n]) k = n;
        if (k < 0) continue;
        const std::string prev = i > 0 ? lower(words[i - 1]) : "", next = i + 1 < words.size() ? lower(words[i + 1]) : "";
        const bool keyWord = prev == "key" || prev == "in" || prev == "dasar" || prev == "kunci" || prev == "of" || prev == "nada";
        const bool modeWord = next == "major" || next == "minor" || next == "mayor" || next == "minör";
        if (!keyWord && !modeWord) continue;
        r.key = k;
        if (next == "minor" && r.scale.empty()) r.scale = "minor";
        if ((next == "major" || next == "mayor") && r.scale.empty()) r.scale = "major";
        break;
    }
    // Instruments by id or name ("suling", "sitar", "gitar listrik").
    struct Iw { const char* word; const char* id; };
    static const Iw aliases[] = {{"gitar listrik", "eguitar"}, {"electric guitar", "eguitar"}, {"gitar", "aguitar"}, {"guitar", "aguitar"},
                                 {"piano", "piano"}, {"organ", "organ"}, {"strings", "analog-strings"}, {"biola", "analog-strings"},
                                 {"seruling", "suling"}, {"flute", "suling"}};
    std::vector<std::pair<size_t, std::string>> found;
    for (const auto& a : aliases) {
        const size_t at = t.find(a.word);
        if (at != std::string::npos && hasWord(t, a.word)
            && std::none_of(found.begin(), found.end(), [&](const auto& f) { return f.second == a.id || (f.first <= at && at < f.first + 6); }))
            found.push_back({at, a.id});
    }
    for (const auto& ins : instrumentLibrary()) {
        if (ins.category != "Indonesia" && ins.category != "World") continue;
        const std::string id = lower(ins.id);
        if (hasWord(t, id) && std::none_of(found.begin(), found.end(), [&](const auto& f) { return f.second == ins.id; }))
            found.push_back({t.find(id), ins.id});
    }
    std::sort(found.begin(), found.end());
    if (!found.empty()) r.lead.clear();
    for (const auto& f : found) r.lead.push_back(f.second);
    return r;
}

std::string describeRequest(const ComposeRequest& r)
{
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const GenreDef& g = genreDef(r.genre);
    const bool sad = r.mood == "Sad" || r.mood == "Dark";
    const std::string scale = !r.scale.empty() && findTuning(r.scale) ? r.scale : (sad ? g.info.sadScale : g.info.scale);
    const Tuning* tn = findTuning(scale);
    std::string s = g.info.name + ", " + std::to_string(static_cast<int>(std::lround(r.bpm > 0 ? r.bpm : g.info.bpm))) + " BPM, ";
    s += std::string(names[r.key >= 0 ? r.key % 12 : (g.info.id == "raga" ? 2 : 0)]) + " " + (tn ? tn->name : scale) + ", " + r.mood + ", ";
    s += std::to_string(r.bars > 0 ? r.bars : g.info.bars) + " bars";
    if (!r.lead.empty()) {
        s += ", lead: ";
        for (size_t i = 0; i < r.lead.size(); ++i) {
            const Instrument* ins = findInstrument(r.lead[i]);
            s += (i ? ", " : "") + (ins ? ins->name : r.lead[i]);
        }
    }
    return s;
}

std::string trackRole(const Track& t)
{
    return t.extra["ai"]["role"].string("");
}

Arrangement composeSong(const ComposeRequest& request, const std::vector<std::string>& skipRoles)
{
    return composeWith(request, skipRoles, nullptr);
}

bool savedRequest(const Project& p, ComposeRequest& out)
{
    const Json& j = p.extra["ai"];
    if (!j.isObject()) return false;
    ComposeRequest r;
    r.prompt = j["prompt"].string("");
    r.genre = j["genre"].string("pop");
    r.mood = j["mood"].string("Happy");
    r.bpm = j["bpm"].number(0);
    r.key = j["key"].integer(-1);
    r.scale = j["scale"].string("");
    r.bars = j["bars"].integer(0);
    r.energy = j["energy"].number(0.6);
    r.complexity = j["complexity"].number(0.5);
    r.swing = j["swing"].number(0);
    for (const auto& l : j["lead"].items()) r.lead.push_back(l.string(""));
    r.seed = static_cast<unsigned>(j["seed"].number(1));
    out = r;
    return true;
}

namespace {
// The request as the song now is (so regenerated parts fit the locked ones).
ComposeRequest pinned(const Project& p, ComposeRequest r)
{
    r.bpm = p.bpm;
    r.key = p.key;
    r.scale = p.scale;
    r.bars = p.bars;
    return r;
}

void writeRequest(Project& p, const ComposeRequest& r, const Json& vars)
{
    p.extra.set("ai", requestToJson(r, vars));
}
} // namespace

void applyComposition(Project& project, const ComposeRequest& request)
{
    ComposeRequest req = request;
    std::vector<std::string> skip;
    bool anyLocked = false;
    for (const auto& t : project.tracks)
        if (t.locked && t.kind == Track::Kind::Instrument) {
            anyLocked = true;
            const std::string role = trackRole(t);
            if (!role.empty()) skip.push_back(role);
        }
    if (anyLocked) { // keep the song's grid so the locked parts still fit
        req.bpm = project.bpm;
        req.key = project.key;
        req.scale = project.scale;
        if (req.bars <= 0) req.bars = project.bars;
    }
    const Json vars = Json::object();
    Arrangement a = composeWith(req, skip, &vars);
    std::vector<Track> kept;
    for (auto& t : project.tracks) {
        if (t.locked || t.kind == Track::Kind::Audio) kept.push_back(std::move(t));
    }
    project.tracks = std::move(kept);
    for (auto& t : a.tracks) {
        t.id = project.newTrackId();
        project.tracks.push_back(std::move(t));
    }
    project.bpm = a.bpm;
    project.key = a.key;
    project.scale = a.scale;
    project.bars = std::max(a.bars, 1);
    project.sections = a.sections;
    project.loopStart = 0;
    project.loopEnd = std::min(project.loopEnd, project.lengthInBeats());
    req.bpm = a.bpm; req.key = a.key; req.scale = a.scale; req.bars = a.bars;
    writeRequest(project, req, vars);
}

bool regenerateSection(Project& project, int section)
{
    ComposeRequest req;
    if (!savedRequest(project, req) || section < 0 || section >= static_cast<int>(project.sections.size())) return false;
    Json vars = project.extra["ai"]["var"].isObject() ? project.extra["ai"]["var"] : Json::object();
    const int count = vars["__sections"].integer(0) + 1;
    vars.set("__sections", count);
    ComposeRequest fresh = pinned(project, req);
    fresh.seed = req.seed * 7919u + static_cast<unsigned>(count) * 104729u;
    const Arrangement a = composeWith(fresh, {}, &vars);
    const Section& sec = project.sections[static_cast<size_t>(section)];
    // The new chords of that stretch (from the same bars of the new song).
    for (const auto& ns : a.sections)
        if (std::fabs(ns.start - sec.start) < 1e-6 && !ns.chords.empty())
            project.sections[static_cast<size_t>(section)].chords = ns.chords;
    const double s0 = sec.start, s1 = sec.end();
    for (auto& t : project.tracks) {
        const std::string role = trackRole(t);
        if (role.empty() || t.locked) continue;
        const Track* src = nullptr;
        for (const auto& nt : a.tracks) if (trackRole(nt) == role) src = &nt;
        t.notes.erase(std::remove_if(t.notes.begin(), t.notes.end(), [&](const Note& x) { return x.start >= s0 - 1e-9 && x.start < s1 - 1e-9; }),
                      t.notes.end());
        for (auto& x : t.notes) if (x.start < s0 && x.end() > s0) x.length = s0 - x.start; // nothing rings into the new part
        if (src)
            for (Note x : src->notes)
                if (x.start >= s0 - 1e-9 && x.start < s1 - 1e-9) { x.length = std::min(x.length, s1 - x.start); t.notes.push_back(x); }
        std::sort(t.notes.begin(), t.notes.end(), [](const Note& x, const Note& y) { return x.start < y.start; });
    }
    writeRequest(project, req, vars);
    return true;
}

bool regeneratePart(Project& project, int trackIndex)
{
    ComposeRequest req;
    if (!savedRequest(project, req) || trackIndex < 0 || trackIndex >= static_cast<int>(project.tracks.size())) return false;
    Track& t = project.tracks[static_cast<size_t>(trackIndex)];
    const std::string role = trackRole(t);
    if (role.empty()) return false;
    Json vars = project.extra["ai"]["var"].isObject() ? project.extra["ai"]["var"] : Json::object();
    // Ensemble parts all come from the balungan: a new variation of the balungan for them.
    const std::string key = role.rfind("ens:", 0) == 0 ? "balungan" : role.substr(0, role.find(':', 4) == std::string::npos ? role.size() : role.find(':', 4));
    vars.set(key, vars[key].integer(0) + 1);
    const Arrangement a = composeWith(pinned(project, req), {}, &vars);
    for (const auto& nt : a.tracks)
        if (trackRole(nt) == role) {
            t.notes = nt.notes;
            Json ai = Json::object();
            ai.set("role", role);
            ai.set("var", vars[key].integer(0));
            t.extra.set("ai", std::move(ai));
            writeRequest(project, req, vars);
            return true;
        }
    return false;
}

} // namespace ohm

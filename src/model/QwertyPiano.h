#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace leeos
{

enum class QwertyScale : uint8_t
{
    Chromatic = 0,
    Major,
    NaturalMinor,
    HarmonicMinor,
    PentatonicMajor,
    PentatonicMinor,
    Blues,
    Dorian,
    Mixolydian
};

inline constexpr int kQwertyScaleCount = 9;

inline const char* qwertyScaleName(QwertyScale scale) noexcept
{
    switch (scale)
    {
    case QwertyScale::Chromatic:       return "Chromatic";
    case QwertyScale::Major:           return "Major";
    case QwertyScale::NaturalMinor:    return "Minor";
    case QwertyScale::HarmonicMinor:   return "Harmonic Minor";
    case QwertyScale::PentatonicMajor: return "Pentatonic Major";
    case QwertyScale::PentatonicMinor: return "Pentatonic Minor";
    case QwertyScale::Blues:           return "Blues";
    case QwertyScale::Dorian:          return "Dorian";
    case QwertyScale::Mixolydian:      return "Mixolydian";
    }
    return "Chromatic";
}

inline std::optional<QwertyScale> parseQwertyScale(std::string_view raw) noexcept
{
    std::string norm;
    norm.reserve(raw.size());
    for (char c : raw)
    {
        if (c == ' ' || c == '_' || c == '-')
            continue;
        norm.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }

    if (norm == "chromatic" || norm == "chrom" || norm == "piano")
        return QwertyScale::Chromatic;
    if (norm == "major" || norm == "maj" || norm == "ionian")
        return QwertyScale::Major;
    if (norm == "naturalminor" || norm == "minor" || norm == "min" || norm == "aeolian")
        return QwertyScale::NaturalMinor;
    if (norm == "harmonicminor" || norm == "harmmin" || norm == "hminor")
        return QwertyScale::HarmonicMinor;
    if (norm == "pentatonicmajor" || norm == "pentmaj" || norm == "majorpentatonic")
        return QwertyScale::PentatonicMajor;
    if (norm == "pentatonicminor" || norm == "pentmin" || norm == "minorpentatonic")
        return QwertyScale::PentatonicMinor;
    if (norm == "blues")
        return QwertyScale::Blues;
    if (norm == "dorian")
        return QwertyScale::Dorian;
    if (norm == "mixolydian" || norm == "mixo")
        return QwertyScale::Mixolydian;
    return std::nullopt;
}

inline const char* pitchClassName(int rootNote) noexcept
{
    static constexpr std::array<const char*, 12> kNames{
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    const int idx = ((rootNote % 12) + 12) % 12;
    return kNames[static_cast<std::size_t>(idx)];
}

inline std::optional<int> parsePitchClass(std::string_view raw) noexcept
{
    if (raw.empty() || raw.size() > 2)
        return std::nullopt;

    const char letter = static_cast<char>(std::toupper(static_cast<unsigned char>(raw[0])));
    int base = -1;
    switch (letter)
    {
    case 'C': base = 0; break;
    case 'D': base = 2; break;
    case 'E': base = 4; break;
    case 'F': base = 5; break;
    case 'G': base = 7; break;
    case 'A': base = 9; break;
    case 'B': base = 11; break;
    default: return std::nullopt;
    }

    if (raw.size() == 2)
    {
        if (raw[1] == '#')
            base = (base + 1) % 12;
        else if (raw[1] == 'b' || raw[1] == 'B')
            base = (base + 11) % 12;
        else
            return std::nullopt;
    }
    return base;
}

inline std::string formatQwertyMidiNote(int midiNote)
{
    const int clamped = std::clamp(midiNote, 0, 127);
    const int oct = (clamped / 12) - 1;
    return std::string(pitchClassName(clamped % 12)) + std::to_string(oct);
}

struct QwertyPianoConfig
{
    int baseOctave = 4; // C4 = MIDI 60
    int velocity = 100; // [10, 127]
    QwertyScale scale = QwertyScale::Chromatic;
    int rootNote = 0; // 0 = C .. 11 = B
    int lastMidiNote = -1;

    float normalizedVelocity() const noexcept
    {
        return static_cast<float>(std::clamp(velocity, 10, 127)) / 127.0f;
    }

    int mapKeyToMidiNote(char ch) const noexcept
    {
        const char lower = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        const int baseC = (std::clamp(baseOctave, 0, 8) + 1) * 12;

        if (scale == QwertyScale::Chromatic)
        {
            int semitoneOffset = -1;
            switch (lower)
            {
            // Lower row: C(baseOctave) .. E(baseOctave + 1)
            case 'z': semitoneOffset = 0;  break;
            case 's': semitoneOffset = 1;  break;
            case 'x': semitoneOffset = 2;  break;
            case 'd': semitoneOffset = 3;  break;
            case 'c': semitoneOffset = 4;  break;
            case 'v': semitoneOffset = 5;  break;
            case 'g': semitoneOffset = 6;  break;
            case 'b': semitoneOffset = 7;  break;
            case 'h': semitoneOffset = 8;  break;
            case 'n': semitoneOffset = 9;  break;
            case 'j': semitoneOffset = 10; break;
            case 'm': semitoneOffset = 11; break;
            case ',': semitoneOffset = 12; break;
            case 'l': semitoneOffset = 13; break;
            case '.': semitoneOffset = 14; break;
            case ';': semitoneOffset = 15; break;
            case '/': semitoneOffset = 16; break;

            // Upper row: C(baseOctave + 1) .. E(baseOctave + 2)
            case 'q': semitoneOffset = 12; break;
            case '2': semitoneOffset = 13; break;
            case 'w': semitoneOffset = 14; break;
            case '3': semitoneOffset = 15; break;
            case 'e': semitoneOffset = 16; break;
            case 'r': semitoneOffset = 17; break;
            case '5': semitoneOffset = 18; break;
            case 't': semitoneOffset = 19; break;
            case '6': semitoneOffset = 20; break;
            case 'y': semitoneOffset = 21; break;
            case '7': semitoneOffset = 22; break;
            case 'u': semitoneOffset = 23; break;
            case 'i': semitoneOffset = 24; break;
            case '9': semitoneOffset = 25; break;
            case 'o': semitoneOffset = 26; break;
            case '0': semitoneOffset = 27; break;
            case 'p': semitoneOffset = 28; break;
            default: return -1;
            }
            return std::clamp(baseC + semitoneOffset, 0, 127);
        }

        // Scale-locked mode: consecutive white-key rows mapped strictly across scale degrees
        static constexpr std::array<char, 10> kLowerRow{'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/'};
        static constexpr std::array<char, 10> kUpperRow{'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p'};

        int degree = -1;
        int octaveOffset = 0;
        for (int i = 0; i < 10; ++i)
        {
            if (kLowerRow[static_cast<std::size_t>(i)] == lower)
            {
                degree = i;
                octaveOffset = 0;
                break;
            }
            if (kUpperRow[static_cast<std::size_t>(i)] == lower)
            {
                degree = i;
                octaveOffset = 1;
                break;
            }
        }
        if (degree < 0)
            return -1;

        static constexpr std::array<int, 7> kMajor{0, 2, 4, 5, 7, 9, 11};
        static constexpr std::array<int, 7> kNaturalMinor{0, 2, 3, 5, 7, 8, 10};
        static constexpr std::array<int, 7> kHarmonicMinor{0, 2, 3, 5, 7, 8, 11};
        static constexpr std::array<int, 5> kPentMajor{0, 2, 4, 7, 9};
        static constexpr std::array<int, 5> kPentMinor{0, 3, 5, 7, 10};
        static constexpr std::array<int, 6> kBlues{0, 3, 5, 6, 7, 10};
        static constexpr std::array<int, 7> kDorian{0, 2, 3, 5, 7, 9, 10};
        static constexpr std::array<int, 7> kMixolydian{0, 2, 4, 5, 7, 9, 10};

        const int* intervals = kMajor.data();
        int count = 7;
        switch (scale)
        {
        case QwertyScale::Major:           intervals = kMajor.data(); count = 7; break;
        case QwertyScale::NaturalMinor:    intervals = kNaturalMinor.data(); count = 7; break;
        case QwertyScale::HarmonicMinor:   intervals = kHarmonicMinor.data(); count = 7; break;
        case QwertyScale::PentatonicMajor: intervals = kPentMajor.data(); count = 5; break;
        case QwertyScale::PentatonicMinor: intervals = kPentMinor.data(); count = 5; break;
        case QwertyScale::Blues:           intervals = kBlues.data(); count = 6; break;
        case QwertyScale::Dorian:          intervals = kDorian.data(); count = 7; break;
        case QwertyScale::Mixolydian:      intervals = kMixolydian.data(); count = 7; break;
        case QwertyScale::Chromatic:       break;
        }

        const int root = ((rootNote % 12) + 12) % 12;
        const int octaveWrap = degree / count;
        const int degIdx = degree % count;
        const int midi = baseC + root + (octaveOffset + octaveWrap) * 12 + intervals[degIdx];
        return std::clamp(midi, 0, 127);
    }

    std::string formatStatusBadge(bool midiRecording) const
    {
        const int lo = mapKeyToMidiNote('z');
        const int hi = mapKeyToMidiNote('p');
        std::string out = "PLAY [Oct " + formatQwertyMidiNote(lo >= 0 ? lo : 60)
            + "-" + formatQwertyMidiNote(hi >= 0 ? hi : 88)
            + " | Vel " + std::to_string(std::clamp(velocity, 10, 127)) + " | ";

        if (scale == QwertyScale::Chromatic)
            out += "Chromatic";
        else
            out += std::string(pitchClassName(rootNote)) + " " + qwertyScaleName(scale);

        if (lastMidiNote >= 0 && lastMidiNote <= 127)
            out += " | " + formatQwertyMidiNote(lastMidiNote);

        if (midiRecording)
            out += " | REC";

        out += "]";
        return out;
    }
};

} // namespace leeos

#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// Parses a 16-bit mono PCM WAV buffer (as produced by AudioCapture) into
// normalized float samples expected by TinyASR ([-1, 1] at 16 kHz).
// Returns false and sets err on malformed or unsupported audio.
inline bool wavToMonoFloat(const std::vector<uint8_t> &wav,
                           std::vector<float> &out, std::string &err) {
    out.clear();
    err.clear();
    if (wav.size() < 12 || std::memcmp(wav.data(), "RIFF", 4) != 0 ||
        std::memcmp(wav.data() + 8, "WAVE", 4) != 0) {
        err = "not a RIFF/WAVE buffer";
        return false;
    }

    bool haveFmt = false;
    uint16_t format = 0;
    uint16_t channels = 0;
    uint32_t sampleRate = 0;
    uint16_t bitsPerSample = 0;
    const uint8_t *pcmData = nullptr;
    size_t pcmSize = 0;

    size_t pos = 12;
    while (pos + 8 <= wav.size()) {
        uint32_t chunkSize = 0;
        std::memcpy(&chunkSize, wav.data() + pos + 4, sizeof(chunkSize));
        const size_t body = pos + 8;
        if (body + chunkSize > wav.size()) {
            err = "truncated WAV chunk";
            return false;
        }
        if (std::memcmp(wav.data() + pos, "fmt ", 4) == 0) {
            if (chunkSize < 16) {
                err = "short fmt chunk";
                return false;
            }
            std::memcpy(&format, wav.data() + body, 2);
            std::memcpy(&channels, wav.data() + body + 2, 2);
            std::memcpy(&sampleRate, wav.data() + body + 4, 4);
            std::memcpy(&bitsPerSample, wav.data() + body + 14, 2);
            haveFmt = true;
        } else if (std::memcmp(wav.data() + pos, "data", 4) == 0) {
            pcmData = wav.data() + body;
            pcmSize = chunkSize;
        }
        pos = body + chunkSize + (chunkSize & 1u);
    }

    if (!haveFmt || !pcmData) {
        err = "missing fmt or data chunk";
        return false;
    }
    if (format != 1 || channels != 1 || bitsPerSample != 16 ||
        sampleRate != 16000) {
        err = "expected 16 kHz mono 16-bit PCM WAV";
        return false;
    }
    if (pcmSize % 2 != 0) {
        err = "odd PCM byte count";
        return false;
    }

    const size_t samples = pcmSize / 2;
    out.resize(samples);
    for (size_t i = 0; i < samples; ++i) {
        int16_t sample = 0;
        std::memcpy(&sample, pcmData + i * 2, sizeof(sample));
        out[i] = static_cast<float>(sample) / 32768.0f;
    }
    return true;
}

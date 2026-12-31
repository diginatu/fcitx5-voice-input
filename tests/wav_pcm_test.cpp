#include "wav_header.h"
#include "wav_pcm.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {
int failures = 0;

void check(bool cond, const std::string &label) {
    if (!cond) {
        std::cerr << "FAIL: " << label << "\n";
        ++failures;
    }
}

std::vector<uint8_t> makeWav(const std::vector<int16_t> &samples) {
    const uint32_t pcmBytes =
        static_cast<uint32_t>(samples.size() * sizeof(int16_t));
    const auto header = buildWavHeader(pcmBytes, 16000, 1, 16);
    std::vector<uint8_t> wav(header.begin(), header.end());
    const auto *p = reinterpret_cast<const uint8_t *>(samples.data());
    wav.insert(wav.end(), p, p + pcmBytes);
    return wav;
}
} // namespace

int main() {
    std::vector<float> out;
    std::string err;

    // Valid 16 kHz mono 16-bit PCM WAV round-trips to normalized floats.
    {
        const std::vector<int16_t> samples{0, 16384, -16384, 32767, -32768};
        check(wavToMonoFloat(makeWav(samples), out, err), "valid wav parses");
        check(err.empty(), "valid wav has no error");
        check(out.size() == samples.size(), "valid wav sample count");
        check(out.size() == 5 && out[0] == 0.0f, "zero sample");
        check(out.size() == 5 && std::fabs(out[1] - 0.5f) < 1e-4f,
              "positive half");
        check(out.size() == 5 && std::fabs(out[2] + 0.5f) < 1e-4f,
              "negative half");
        check(out.size() == 5 && out[3] > 0.999f, "max positive");
        check(out.size() == 5 && out[4] == -1.0f, "min negative");
    }

    // Rejects non-WAV data.
    {
        const std::vector<uint8_t> junk{'n', 'o', 'p', 'e', 0, 1, 2, 3,
                                        4, 5, 6, 7};
        check(!wavToMonoFloat(junk, out, err), "junk rejected");
        check(!err.empty(), "junk has error");
    }

    // Rejects a WAV with the wrong sample rate.
    {
        const std::vector<int16_t> samples{1, 2, 3};
        const auto header = buildWavHeader(6, 44100, 1, 16);
        std::vector<uint8_t> wav(header.begin(), header.end());
        const auto *p = reinterpret_cast<const uint8_t *>(samples.data());
        wav.insert(wav.end(), p, p + 6);
        check(!wavToMonoFloat(wav, out, err), "wrong sample rate rejected");
    }

    // Rejects a truncated data chunk.
    {
        auto wav = makeWav({1, 2, 3});
        wav.resize(wav.size() - 2);
        check(!wavToMonoFloat(wav, out, err), "truncated data rejected");
    }

    // Odd PCM byte count is invalid for 16-bit samples.
    {
        const auto header = buildWavHeader(3, 16000, 1, 16);
        std::vector<uint8_t> wav(header.begin(), header.end());
        wav.insert(wav.end(), {1, 0, 0});
        check(!wavToMonoFloat(wav, out, err), "odd pcm bytes rejected");
    }

    if (failures == 0) {
        std::cout << "wav_pcm_test: OK\n";
    }
    return failures == 0 ? 0 : 1;
}

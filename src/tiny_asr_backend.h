#pragma once

#include "speech_recognizer.h"
#include "tinylid.h"
#include "tinyasr.h"

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

// Local TinyASR backend. Loads models lazily and serializes inference because
// tinyasr's built-in thread pool is configured per model.
//
// Model directory expects the upstream TelegramMessenger/TinyASR files:
//   en-ru-uk.tzf, bn.tzf, silero_vad.onnx, tinylid.bin
class TinyAsrBackend {
public:
    ~TinyAsrBackend();

    // Synchronous; call from a worker thread. Returns transcript, sets err on
    // failure.
    std::string transcribeWav(const std::vector<uint8_t> &wav,
                              const RecognizerConfig &config, std::string &err);

private:
    std::string detectLanguage(const std::string &modelDir,
                               const std::vector<float> &pcm, int threads,
                               std::string &err);
    tinyasr_models *loadModel(const std::string &path,
                              const std::string &vadPath, int threads,
                              std::string &err);
    TinylidModel *loadLid(const std::string &path,
                          const std::string &vadPath, int threads);
    void clearCaches();

    std::mutex mutex_;
    std::map<std::string, tinyasr_models *> models_;
    std::map<std::string, TinylidModel *> lidModels_;
    std::string activeModelDir_;
    int activeThreads_ = 0;
};

#include "tiny_asr_backend.h"
#include "tiny_asr_json.h"
#include "wav_pcm.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace {
constexpr const char *kEnglishModel = "en-ru-uk.tzf";
constexpr const char *kBengaliModel = "bn.tzf";
constexpr const char *kVadModel = "silero_vad.onnx";
constexpr const char *kLidModel = "tinylid.bin";
constexpr size_t kFeedChunk = 16000; // 1 second

bool readFile(const std::string &path, std::vector<uint8_t> &out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(in),
               std::istreambuf_iterator<char>());
    return true;
}

} // namespace

void TinyAsrBackend::clearCaches() {
    for (auto &[key, model] : models_) {
        tinyasr_free(model);
    }
    for (auto &[key, model] : lidModels_) {
        tinylid_free(model);
    }
    models_.clear();
    lidModels_.clear();
}

TinyAsrBackend::~TinyAsrBackend() {
    clearCaches();
}

tinyasr_models *TinyAsrBackend::loadModel(const std::string &path,
                                          const std::string &vadPath,
                                          int threads, std::string &err) {
    const std::string key = path + "\n" + vadPath;
    auto it = models_.find(key);
    if (it != models_.end()) {
        return it->second;
    }
    char loadErr[512] = {0};
    tinyasr_models *m = tinyasr_load_file(
        path.c_str(), vadPath.c_str(), loadErr, sizeof loadErr);
    if (!m) {
        err = loadErr[0] ? std::string(loadErr)
                         : "cannot load TinyASR model: " + path;
        return nullptr;
    }
    if (threads > 0) {
        tinyasr_set_threads(m, static_cast<uint32_t>(threads));
    }
    models_.emplace(key, m);
    return m;
}

TinylidModel *TinyAsrBackend::loadLid(const std::string &path,
                                      const std::string &vadPath,
                                      int threads) {
    const std::string key = path + "\n" + vadPath;
    auto it = lidModels_.find(key);
    if (it != lidModels_.end()) {
        return it->second;
    }
    std::vector<uint8_t> data;
    if (!readFile(path, data)) {
        return nullptr;
    }
    TinylidModel *m = tinylid_load(data.data(), data.size());
    if (!m) {
        return nullptr;
    }
    std::vector<uint8_t> vad;
    if (readFile(vadPath, vad) && !vad.empty()) {
        tinylid_set_vad(m, vad.data(), vad.size());
    }
    if (threads > 0) {
        tinylid_set_threads(m, static_cast<uint32_t>(threads));
    }
    lidModels_.emplace(key, m);
    return m;
}

std::string TinyAsrBackend::detectLanguage(const std::string &modelDir,
                                           const std::vector<float> &pcm,
                                           int threads, std::string &err) {
    const std::string vadPath =
        (std::filesystem::path(modelDir) / kVadModel).string();
    const std::string lidPath =
        (std::filesystem::path(modelDir) / kLidModel).string();
    TinylidModel *m = loadLid(lidPath, vadPath, threads);
    if (!m) {
        err = "cannot load language ID model: " + lidPath;
        return {};
    }
    char lang[32] = {0};
    if (tinylid_detect(m, pcm.data(), pcm.size(), "en,bn", lang,
                       sizeof lang, nullptr) != 1) {
        err = "no speech detected";
        return {};
    }
    return std::string(lang);
}

std::string TinyAsrBackend::transcribeWav(const std::vector<uint8_t> &wav,
                                          const RecognizerConfig &config,
                                          std::string &err) {
    err.clear();
    std::vector<float> pcm;
    if (!wavToMonoFloat(wav, pcm, err)) {
        return {};
    }
    if (pcm.empty()) {
        err = "no audio";
        return {};
    }

    std::lock_guard<std::mutex> lock(mutex_);
    const int threads = std::clamp(config.tinyAsrThreads, 1, 8);
    const char *homeEnv = std::getenv("HOME");
    const std::string modelDir = expandTinyAsrModelDir(
        config.tinyAsrModelDir, homeEnv ? homeEnv : "");
    if (modelDir != activeModelDir_ || threads != activeThreads_) {
        clearCaches();
        activeModelDir_ = modelDir;
        activeThreads_ = threads;
    }
    const std::filesystem::path dir(modelDir);

    std::string detected;
    if (config.tinyAsrLanguage == TinyAsrLanguageMode::Auto) {
        detected = detectLanguage(modelDir, pcm, threads, err);
        if (detected.empty()) {
            return {};
        }
    }
    const std::string lang = tinyAsrLanguageFor(config.tinyAsrLanguage, detected);
    if (lang.empty()) {
        err = "unsupported language";
        return {};
    }

    const std::string modelPath =
        (dir / (lang == "bn" ? kBengaliModel : kEnglishModel)).string();
    const std::string vadPath = (dir / kVadModel).string();
    tinyasr_models *m = loadModel(modelPath, vadPath, threads, err);
    if (!m) {
        return {};
    }

    char sessionErr[512] = {0};
    tinyasr_file *f =
        tinyasr_file_new(m, lang.c_str(), 4, sessionErr, sizeof sessionErr);
    if (!f) {
        err = sessionErr[0] ? sessionErr : "failed to start transcription";
        return {};
    }

    std::vector<tinyasr_json::Word> words;
    auto drain = [&]() {
        while (const char *json = tinyasr_file_next(f)) {
            tinyasr_json::parseWords(json, words);
        }
    };
    for (size_t i = 0; i < pcm.size(); i += kFeedChunk) {
        tinyasr_file_push(f, pcm.data() + i,
                          std::min(kFeedChunk, pcm.size() - i));
        drain();
    }
    tinyasr_file_finish(f);
    drain();
    tinyasr_file_free(f);

    std::string text;
    for (const auto &word : words) {
        if (!text.empty() && !word.join) {
            text.push_back(' ');
        }
        text += word.text;
    }
    text = trimTranscript(text);
    if (text.empty()) {
        err = "no speech recognized";
        return {};
    }
    return text;
}

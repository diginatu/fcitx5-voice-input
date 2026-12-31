#include "speech_recognizer.h"

#include <cassert>
#include <iostream>
#include <string>

namespace {
int failures = 0;

void expectEqual(const std::string &actual, const std::string &expected,
                 const std::string &label) {
    if (actual != expected) {
        std::cerr << "FAIL: " << label << " expected='" << expected
                  << "' actual='" << actual << "'\n";
        ++failures;
    }
}

void expectBool(bool actual, bool expected, const std::string &label) {
    if (actual != expected) {
        std::cerr << "FAIL: " << label << " expected=" << expected
                  << " actual=" << actual << "\n";
        ++failures;
    }
}
} // namespace

int main() {
    expectEqual(trimTranscript("hello"), "hello", "no whitespace");
    expectEqual(trimTranscript("hello\n"), "hello", "trailing newline");
    expectEqual(trimTranscript("hello \t\r\n"), "hello", "trailing mixed");
    expectEqual(trimTranscript("  hi"), "  hi", "leading preserved");
    expectEqual(trimTranscript(""), "", "empty");
    expectEqual(trimTranscript("   "), "", "all whitespace");
    expectEqual(trimTranscript("line1\nline2\n"), "line1\nline2",
                "internal newline kept");

    // Whisper ASR webservice backend: legacy field name, no model/auth.
    {
        RecognizerConfig cfg;
        cfg.endpoint = "http://localhost:9000/asr";
        cfg.backend = RecognizerBackend::WhisperAsrWebservice;
        cfg.model = "ignored";
        cfg.apiKey = "ignored";
        RequestSpec spec = buildRequestSpec(cfg);
        expectEqual(spec.fileFieldName, "audio_file", "whisper field name");
        expectBool(spec.sendModel, false, "whisper no model");
        expectBool(spec.sendResponseFormatText, false, "whisper no response_format");
        expectBool(spec.sendAuthHeader, false, "whisper no auth");
    }

    // OpenAI-compatible backend without an API key.
    {
        RecognizerConfig cfg;
        cfg.endpoint = "http://localhost:8000/v1/audio/transcriptions";
        cfg.backend = RecognizerBackend::OpenAICompatible;
        cfg.model = "Systran/faster-whisper-small";
        cfg.apiKey = "";
        RequestSpec spec = buildRequestSpec(cfg);
        expectEqual(spec.fileFieldName, "file", "openai field name");
        expectBool(spec.sendModel, true, "openai sends model");
        expectBool(spec.sendResponseFormatText, true, "openai response_format=text");
        expectBool(spec.sendAuthHeader, false, "openai no auth without key");
        expectBool(spec.sendPrompt, false, "openai no prompt when empty");
    }

    // OpenAI-compatible backend with a prompt set: send the prompt field.
    {
        RecognizerConfig cfg;
        cfg.backend = RecognizerBackend::OpenAICompatible;
        cfg.model = "whisper-1";
        cfg.prompt = "technical jargon, ACME Corp";
        RequestSpec spec = buildRequestSpec(cfg);
        expectBool(spec.sendPrompt, true, "openai sends prompt when set");
    }

    // Whisper backend ignores the prompt field even when set.
    {
        RecognizerConfig cfg;
        cfg.backend = RecognizerBackend::WhisperAsrWebservice;
        cfg.prompt = "ignored";
        RequestSpec spec = buildRequestSpec(cfg);
        expectBool(spec.sendPrompt, false, "whisper no prompt");
    }

    // OpenAI-compatible backend with an API key set.
    {
        RecognizerConfig cfg;
        cfg.backend = RecognizerBackend::OpenAICompatible;
        cfg.model = "whisper-1";
        cfg.apiKey = "sk-test";
        RequestSpec spec = buildRequestSpec(cfg);
        expectBool(spec.sendAuthHeader, true, "openai auth with key");
    }

    // Local TinyASR backend selects the language and model filename without
    // touching fcitx or the TinyASR library.
    {
        expectEqual(tinyAsrLanguageFor(TinyAsrLanguageMode::English), "en",
                    "tinyasr english");
        expectEqual(tinyAsrLanguageFor(TinyAsrLanguageMode::Bengali), "bn",
                    "tinyasr bengali");
        expectEqual(tinyAsrLanguageFor(TinyAsrLanguageMode::Auto), "",
                    "tinyasr auto needs detection");
        expectEqual(tinyAsrLanguageFor(TinyAsrLanguageMode::Auto, "bn"),
                    "bn", "tinyasr auto bn");
        expectEqual(tinyAsrLanguageFor(TinyAsrLanguageMode::Auto, "en"),
                    "en", "tinyasr auto en");
        expectEqual(tinyAsrLanguageFor(TinyAsrLanguageMode::Auto, "ru"),
                    "en", "tinyasr auto falls back to en");
        expectEqual(expandTinyAsrModelDir("~/models", "/home/me"),
                    "/home/me/models", "expand leading tilde slash");
        expectEqual(expandTinyAsrModelDir("~", "/home/me"), "/home/me",
                    "expand bare tilde");
        expectEqual(expandTinyAsrModelDir("/abs/models", "/home/me"),
                    "/abs/models", "absolute path unchanged");
        expectEqual(expandTinyAsrModelDir("relative", "/home/me"),
                    "relative", "relative path unchanged");
        expectEqual(expandTinyAsrModelDir("~/models", ""), "~/models",
                    "no HOME leaves path unchanged");
    }

    if (failures == 0) {
        std::cout << "All speech_recognizer tests passed\n";
    }
    return failures == 0 ? 0 : 1;
}

#pragma once
#include <fcitx-config/configuration.h>
#include <fcitx-config/enum.h>
#include <fcitx-config/option.h>
#include <fcitx-config/rawconfig.h>
#include <fcitx-utils/i18n.h>
#include <fcitx-utils/key.h>

#include <string>

// Which speech-to-text backend to use. TinyAsrLocal is only offered when the
// addon was compiled with VOICEINPUT_ENABLE_TINYASR=ON.
#ifdef VOICEINPUT_WITH_TINYASR
enum class ApiFormat { WhisperAsrWebservice, OpenAICompatible, TinyAsrLocal };

FCITX_CONFIG_ENUM_NAME_WITH_I18N(ApiFormat, "Whisper ASR webservice",
                                 "OpenAI-compatible (speaches/OpenAI)",
                                 "TinyASR (local, offline)");
#else
enum class ApiFormat { WhisperAsrWebservice, OpenAICompatible };

FCITX_CONFIG_ENUM_NAME_WITH_I18N(ApiFormat, "Whisper ASR webservice",
                                 "OpenAI-compatible (speaches/OpenAI)");
#endif

#ifdef VOICEINPUT_WITH_TINYASR
enum class TinyAsrLanguage { Auto, English, Bengali };

FCITX_CONFIG_ENUM_NAME_WITH_I18N(TinyAsrLanguage, "Auto (detect)",
                                 "English", "Bengali");

#define VOICEINPUT_TINYASR_OPTIONS(...) __VA_ARGS__
#else
#define VOICEINPUT_TINYASR_OPTIONS(...)
#endif

FCITX_CONFIGURATION(
    VoiceInputConfig,
    fcitx::KeyListOption activationKey{
        this,
        "ActivationKey",
        "Activation key",
        {fcitx::Key{FcitxKey_F12}},
        fcitx::KeyListConstrain({fcitx::KeyConstrainFlag::AllowModifierLess})};
    fcitx::KeyListOption cancelKey{
        this,
        "CancelKey",
        "Cancel key",
        {fcitx::Key{FcitxKey_Escape}},
        fcitx::KeyListConstrain({fcitx::KeyConstrainFlag::AllowModifierLess})};
    fcitx::OptionWithAnnotation<ApiFormat, ApiFormatI18NAnnotation> apiFormat{
        this, "ApiFormat", "API format", ApiFormat::WhisperAsrWebservice};
    fcitx::Option<std::string> endpoint{
        this, "Endpoint", "STT endpoint URL",
        "http://localhost:9000/asr?output=txt&encode=false"};
    fcitx::Option<std::string> model{
        this, "Model", "Model (OpenAI-compatible backends)",
        "Systran/faster-whisper-small"};
    fcitx::Option<std::string> apiKey{
        this, "ApiKey", "API key (OpenAI-compatible backends)", ""};
    fcitx::Option<std::string> prompt{
        this, "Prompt", "Prompt (OpenAI-compatible backends)", ""};
    VOICEINPUT_TINYASR_OPTIONS(
    fcitx::Option<std::string> tinyAsrModelDir{
        this, "TinyAsrModelDir", "TinyASR model directory",
        "/usr/share/tinyasr/models"};
    fcitx::OptionWithAnnotation<TinyAsrLanguage,
                                TinyAsrLanguageI18NAnnotation>
        tinyAsrLanguage{this, "TinyAsrLanguage", "TinyASR language",
                        TinyAsrLanguage::Auto};
    fcitx::Option<int, fcitx::IntConstrain> tinyAsrThreads{
        this, "TinyAsrThreads", "TinyASR worker threads", 4,
        fcitx::IntConstrain(1, 8)};)
    fcitx::Option<bool> historyEnabled{
        this, "HistoryEnabled", "Save history for recovery", true};
    fcitx::Option<int, fcitx::IntConstrain> historySize{
        this, "HistorySize", "Max history entries", 50,
        fcitx::IntConstrain(1)};
    fcitx::KeyListOption retryKey{
        this,
        "RetryKey",
        "Retry last failed recording",
        {},
        fcitx::KeyListConstrain({fcitx::KeyConstrainFlag::AllowModifierLess})};
    fcitx::KeyListOption recommitKey{
        this,
        "RecommitKey",
        "Re-commit last transcript",
        {},
        fcitx::KeyListConstrain({fcitx::KeyConstrainFlag::AllowModifierLess})};
    fcitx::KeyListOption historyKey{
        this,
        "HistoryKey",
        "Open history picker",
        {},
        fcitx::KeyListConstrain({fcitx::KeyConstrainFlag::AllowModifierLess})};);

# Fcitx5 Voice Input Module

A Fcitx5 module that enables voice input via a global hotkey. It's designed as a "Quick Phrase" style module, meaning it works on top of your existing Input Method Engine (IME) without needing to switch.

Press a hotkey, speak, and the recognized text will be committed to your currently focused application.

## Installation

### Arch Linux / Manjaro (AUR)

```bash
# Using an AUR helper
paru -S fcitx5-voice-input-git
# or
yay -S fcitx5-voice-input-git

# Manual AUR install
git clone https://aur.archlinux.org/fcitx5-voice-input-git.git
cd fcitx5-voice-input-git
makepkg -si
```

After installing, restart Fcitx5 (`fcitx5 -r`) and start a Whisper-compatible or OpenAI-compatible STT server (see **Prerequisites → Speech Recognition Server**).

### From Source

See **Build and Install** below.

## High-level Architecture

- The module loads with Fcitx5 and registers a configurable activation hotkey (default `F12`).
- When the hotkey is pressed, the module starts capturing 16 kHz mono PCM audio via PulseAudio into an in-memory WAV buffer and shows a "Listening…" indicator. Press the hotkey again to finalize the buffer, or the cancel key (default `Esc`) to discard it.
- The finalized WAV buffer is POSTed as `multipart/form-data` to a Whisper-compatible or OpenAI-compatible HTTP endpoint via libcurl, on a detached worker thread, while a "Transcribing…" indicator is shown. The endpoint, API format, model, API key, and prompt are all configurable (default endpoint `http://localhost:9000/asr?output=txt&encode=false`).
- Once the request returns, the transcribed text is dispatched back to the Fcitx event loop and committed to the active input context. On failure, a brief `Error: …` indicator is shown (and the error is logged via `FCITX_WARN`). The user cannot cancel an in-flight STT request.

## Prerequisites

### Runtime

- Linux with Fcitx5 installed and running.
- A PulseAudio-compatible sound server with a default record source (PipeWire's `pipewire-pulse` works too) — this is what `pa_simple_new` connects to for capture.
- A Whisper-compatible or OpenAI-compatible HTTP STT server reachable at the configured endpoint (see **Speech Recognition Server** below).

### Build

In addition to the runtime requirements:

- C++20 compiler, CMake ≥ 3.21, Ninja, pkg-config, gettext.
- Development headers for Fcitx5 (core/utils/config), PulseAudio, and libcurl.

On Debian/Ubuntu:

```bash
sudo apt install build-essential cmake ninja-build gettext pkg-config \
  libfcitx5core-dev libfcitx5utils-dev libfcitx5config-dev \
  libpulse-dev libcurl4-openssl-dev
```

### Speech Recognition Server

This module supports two HTTP speech-to-text backends and an optional local offline backend, selected via the **API format** option (see **Configuration**):

**1. Whisper ASR webservice.** A [whisper-asr-webservice](https://github.com/ahmetoner/whisper-asr-webservice)-compatible server. By default it targets `http://localhost:9000/asr?output=txt&encode=false`:

- `output=txt` makes the server return the transcript as a plain text body (no JSON parsing required).
- `encode=false` skips the server-side ffmpeg re-encode step, because the addon already sends a 16 kHz mono S16LE WAV that Whisper accepts natively.

A quick way to bring one up locally is the upstream Docker image:

```bash
docker run -d -p 9000:9000 --name whisper \
  onerahmet/openai-whisper-asr-webservice:latest
```

**2. OpenAI-compatible (speaches / OpenAI).** Any server implementing the OpenAI `POST /v1/audio/transcriptions` API, such as [speaches](https://github.com/speaches-ai/speaches). Set **API format** to *OpenAI-compatible*, point **Endpoint** at e.g. `http://localhost:8000/v1/audio/transcriptions`, and set **Model** to a model the server has loaded (e.g. `Systran/faster-whisper-small`). If the server requires authentication, set **API key** (sent as `Authorization: Bearer <key>`). Optionally set a **Prompt** to bias the transcription (e.g. domain vocabulary or proper nouns); when non-empty it is sent as the `prompt` field. The addon sends the audio as multipart field `file`, includes the `model` field, and requests `response_format=text`.

The endpoint, API format, model, API key, and prompt are all user-configurable (along with the activation and cancel keys); see **Configuration** below. Changes persist to `~/.config/fcitx5/conf/voiceinput.conf`.

**3. TinyASR (local, offline).** [TinyASR](https://github.com/dkaraush/tinyasr) is a small CPU-only Zipformer ASR library with no server or network required. Build the addon with `-DVOICEINPUT_ENABLE_TINYASR=ON` and point CMake at a TinyASR build:
```bash
# from the TinyASR source checkout:
cargo build --release --features c-api   # produces target/release/libtinyasr.a
# build this addon:
cmake -B build -G Ninja -DVOICEINPUT_ENABLE_TINYASR=ON -DTINYASR_ROOT=/path/to/tinyasr-checkout
cmake --build build && ctest --test-dir build --output-on-failure
```
`TINYASR_ROOT` must contain `include/tinyasr.h` and `include/tinylid.h`; CMake looks for `lib/libtinyasr.a` first and falls back to the Cargo output `target/release/libtinyasr.a`.

Set **API format** to *TinyASR (local, offline)* and **TinyASR model directory** to a folder containing `en-ru-uk.tzf`, `bn.tzf`, `silero_vad.onnx`, and `tinylid.bin` (from the TelegramMessenger/TinyASR model downloads). **TinyASR language** selects `Auto` (uses `tinylid` to choose English or Bangla per recording), `English`, or `Bengali`; **TinyASR worker threads** controls CPU threads. The model directory defaults to `/usr/share/tinyasr/models` for system installs; set it to your user path (e.g. `~/.local/share/tinyasr/models`) for local use.

## Directory Structure

```
fcitx5-voiceinput/
├── CMakeLists.txt
├── src/
│   ├── CMakeLists.txt
│   ├── voiceinput-module.{h,cpp}
│   ├── audio_capture.{h,cpp}      # PulseAudio capture into a WAV buffer
│   ├── wav_header.h               # 44-byte RIFF/PCM header builder
│   ├── speech_recognizer.{h,cpp}  # libcurl POST to Whisper-/OpenAI-compatible HTTP STT
│   ├── history.{h,cpp}            # on-disk history of transcripts + failed recordings
│   ├── listen_session.h           # which job owns the indicator / recording state
│   ├── voiceinput_config.h        # FCITX_CONFIGURATION schema (keys, endpoint, format, …)
│   └── voiceinput.conf{,.in}
├── tests/
│   ├── CMakeLists.txt
│   ├── wav_header_test.cpp           # CTest target: ctest -R wav_header_test
│   ├── speech_recognizer_test.cpp    # CTest target: ctest -R speech_recognizer_test
│   ├── voiceinput_config_test.cpp    # CTest target: ctest -R voiceinput_config_test
│   ├── history_test.cpp              # CTest target: ctest -R history_test
│   └── listen_session_test.cpp       # CTest target: ctest -R listen_session_test
├── data/
└── ...
```

## Build and Install

See **Prerequisites** above for the packages you need to install first.

**1. Build**

The repo ships a `Makefile` wrapper. From the repo root:

```bash
make                # fresh debug build into ./build via cmake + ninja
make build-release  # optimized release build (matches the AUR PKGBUILD)
```

**2. Test**

```bash
make test           # build if needed, then run ctest --output-on-failure
```

**3. Install and Run**

```bash
sudo make install
fcitx5 -r           # restart Fcitx5 to load the new addon
```

**4. Publish to AUR**

```bash
make publish        # bump pkgver in aur/PKGBUILD, commit, and push
                    # pushing triggers the aur-publish GitHub Actions workflow
```
## Usage

After installing the addon, restarting Fcitx5, and starting a Whisper-compatible or OpenAI-compatible STT server at the configured endpoint (see **Prerequisites → Speech Recognition Server** above):

1. Focus any text field.
2. Press **F12** — a "Listening…" indicator appears in the input panel.
3. Speak your phrase.
4. Press **F12** again — the indicator changes to "Transcribing…" and the recorded WAV is uploaded in the background. Within ~1–3 s (depending on the server and model size) the transcript is committed into the focused field. If the request fails, a brief `Error: …` indicator is shown instead.
5. To cancel while recording, press **Esc** — the buffer is discarded and nothing is uploaded. Once the request is in flight, it cannot be cancelled.

You do not have to wait for a transcript before recording again: pressing **F12** while "Transcribing…" is shown starts a new recording, and the earlier transcript is still committed (and saved to history) when it arrives.

The addon logs to wherever your Fcitx5 instance logs (e.g. `journalctl --user -u fcitx5` on systemd setups, or its stderr if you started it manually). Useful lines:

- `voiceinput: captured N bytes` — capture finished, request fired. `N` should be roughly `44 + 32000 * seconds_spoken`.
- `voiceinput: STT error: …` — the server returned non-2xx or libcurl reported a transport error (e.g. connection refused if the STT server isn't running). The same message is shown on-screen as an `Error: …` indicator for a few seconds.
- `voiceinput: stale capture session; dropping it` — a previous recording was never finished or cancelled, so it is discarded and the new one starts anyway. This should not happen; please report it if it does.

## History and Recovery

To make recovery possible when a transcription is lost, the addon keeps a small on-disk history under `~/.local/share/fcitx5/voiceinput/history/` (respecting `$XDG_DATA_HOME`). It is enabled by default (`HistoryEnabled`).

- **Successful transcripts** are always saved as timestamped `.txt` files (e.g. `20260711-143502.txt`).
- **Failed recordings** — those whose STT request errored — are saved as timestamped `.wav` files so they can be re-transcribed without re-speaking. Successful recordings' audio is never written to disk; only their transcript text is kept.

At most `HistorySize` entries (default 50) are retained; the oldest are pruned as new ones arrive. At 16 kHz mono, audio is roughly 1.9 MB per minute, so a failed recording occupies memory twice briefly while it is copied for saving.

Three optional hotkeys drive recovery (all unbound by default — assign them in `fcitx5-configtool`):

- **`RetryKey`** re-transcribes the newest failed recording. On success the text is committed, saved as a new transcript, and the `.wav` is deleted.
- **`RecommitKey`** commits the newest saved transcript into the focused field again — useful when a transcript landed in the wrong window.
- **`HistoryKey`** opens a candidate-list picker of recent entries (newest first): transcripts show a ~40-character preview, failed recordings show `[failed recording <timestamp>]`. Select with the number keys (or arrows + Enter); selecting a transcript commits it and selecting a failed recording retries it. `Esc` closes the picker.

## Testing

Unit tests are built alongside the addon and registered with CTest:

```bash
make test                          # build if needed, then run all tests
cd build && ctest -R wav_header_test           # single test by name
cd build && ctest -R speech_recognizer_test
cd build && ctest -R voiceinput_config_test
```

Current coverage:

- `wav_header_test` — verifies the 44-byte RIFF/PCM header builder (`src/wav_header.h`).
- `speech_recognizer_test` — verifies the inline `trimTranscript()` helper (trailing-whitespace stripping) and `buildRequestSpec()` (the per-backend request shape: Whisper uses field `audio_file` with no model/auth; OpenAI-compatible uses field `file` with `model` + `response_format=text`, sends a `prompt` part only when a prompt is set, and a `Bearer` auth header only when an API key is set) from `src/speech_recognizer.h`.
- `voiceinput_config_test` — verifies `VoiceInputConfig` defaults and a `RawConfig` round-trip (`src/voiceinput_config.h`).
- `history_test` — verifies the `History` component (`src/history.{h,cpp}`): save/read round-trips for transcripts and failed audio, newest-first ordering, pruning beyond `HistorySize`, timestamp-collision suffixing, the `latest*` lookups, and `remove`.

The libcurl HTTP path and the Fcitx5 addon integration are not unit-tested; verify them manually using the steps under **Usage**. When adding new pure-function tests, follow the same mutation-check discipline used elsewhere in the project: briefly break the implementation, confirm the new test fails, then revert.

## Configuration

The addon exposes the following user-configurable options, defined in `src/voiceinput_config.h` via the `FCITX_CONFIGURATION` macro. Edit them from `fcitx5-configtool` → Addons → Voice Input → Configure (or the Plasma input-method module). Changes are persisted to `~/.config/fcitx5/conf/voiceinput.conf`.

| Option | Default | Purpose |
| --- | --- | --- |
| `ActivationKey` | `F12` | Key (or list of keys) that toggles recording on and off. |
| `CancelKey` | `Escape` | Key (or list of keys) that aborts an active recording. Has no effect once the WAV has been sent to the STT server. |
| `ApiFormat` | `Whisper ASR webservice` | Backend: `Whisper ASR webservice`, `OpenAI-compatible` (speaches/OpenAI), or `TinyASR (local, offline)` when built with `VOICEINPUT_ENABLE_TINYASR=ON`. HTTP formats choose multipart fields; TinyASR uses the `TinyAsr*` options below. |
| `Endpoint` | `http://localhost:9000/asr?output=txt&encode=false` | HTTP endpoint that receives the WAV as multipart/form-data. For the Whisper backend the audio field is `audio_file`; for the OpenAI-compatible backend it is `file`. Changing it rebuilds the in-process recognizer on save; in-flight requests keep using their original config. |
| `Model` | `Systran/faster-whisper-small` | Model name sent to OpenAI-compatible backends (ignored by the Whisper backend). |
| `ApiKey` | (empty) | When set, sent as `Authorization: Bearer <key>` to OpenAI-compatible backends. Leave empty if the server needs no auth. |
| `Prompt` | (empty) | When set, sent as the `prompt` field to OpenAI-compatible backends to bias transcription (e.g. domain vocabulary, proper nouns). Ignored by the Whisper backend. |
| `TinyAsrModelDir` | `/usr/share/tinyasr/models` | Directory holding TinyASR model files for the local backend (`en-ru-uk.tzf`, `bn.tzf`, `silero_vad.onnx`, `tinylid.bin`). |
| `TinyAsrLanguage` | `Auto (detect)` | Language for the local TinyASR backend: `Auto` (tinylid detection), `English`, or `Bengali`. |
| `TinyAsrThreads` | `4` | Worker threads for the local TinyASR backend (1–8). |
| `HistoryEnabled` | `true` | Save history for recovery (see **History and Recovery** below). When off, nothing is written and the recovery hotkeys report "No history". |
| `HistorySize` | `50` | Maximum number of history entries kept. Older entries are pruned when the count is exceeded. |
| `RetryKey` | (unbound) | Re-transcribes the most recent failed recording through the current recognizer config. On success the transcript is committed and the saved audio is removed. |
| `RecommitKey` | (unbound) | Commits the most recent saved transcript into the focused input context again. |
| `HistoryKey` | (unbound) | Opens a candidate-list picker of recent history entries; select a transcript to commit it or a failed recording to retry it. `Esc` closes it. |

The addon descriptor itself (`src/voiceinput.conf.in` → installed to `addon/`) marks the addon as `Configurable=True`. The configuration schema is exposed at runtime via `VoiceInputModule::getConfig()`, so no separate `configdesc/` file is needed.

## Core Implementation Concepts

The module is implemented as a C++ class `VoiceInputModule` that inherits from `fcitx::AddonInstance`. The key API patterns are:

-   **Constructor:** The constructor receives a pointer to the main `fcitx::Instance` object. This pointer is stored as a member variable (`instance_`) and is essential for interacting with the rest of Fcitx.
-   **Factory:** Fcitx5 uses a factory pattern to create addons. A custom factory class (e.g., `VoiceInputModuleFactory`) must be defined. This factory's `create` method gets the `Instance` pointer from the `AddonManager` and passes it to the `VoiceInputModule`'s constructor.
-   **Factory Registration:** The `FCITX_ADDON_FACTORY_V2` macro is used to register the custom factory class with Fcitx.
-   **Event Handling:** The module uses `instance_->watchEvent()` to register a listener for key presses, which is used to detect the hotkey.

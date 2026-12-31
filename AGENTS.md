## Agent Guide: fcitx5-voice-input

This file is for agentic coding tools (Cursor, Copilot agents, OpenAI, etc.) working in this repository.
Read this fully before making code or build changes.

---

### 1. Repository Overview

- C++20 project that implements a Fcitx5 addon for voice input.
- Build system is CMake; `Makefile` wraps configuration and Ninja builds.
- Main custom module lives in `src/` (`voiceinput-module.*`, `audio_capture.*`, `speech_recognizer.*`, `wav_header.h`, `listen_session.h`).
- Runtime flow: a configurable hotkey (default `F12`) starts listening, audio is captured via PulseAudio into an in-memory WAV buffer on a detached worker thread and delivered back asynchronously (see `audio_capture` / `capture_delivery` below), then the buffer is POSTed as `multipart/form-data` to a Whisper-compatible or OpenAI-compatible (speaches/OpenAI) HTTP endpoint via libcurl on a detached worker thread (default `http://localhost:9000/asr?output=txt&encode=false`; the multipart field and extra parts depend on the selected API format), and the resulting transcript is dispatched back to the Fcitx event loop and committed to the active input context.
- Addon descriptor template: `src/voiceinput.conf.in` (configured via CMake to produce `voiceinput.conf` for `addon/`).
- User-facing configuration schema: defined in C++ via `FCITX_CONFIGURATION` in `src/voiceinput_config.h` (`VoiceInputConfig` — hotkeys, HTTP endpoint/API format, and TinyASR options such as `TinyAsrModelDir`). Exposed at runtime via `VoiceInputModule::getConfig()` / `setConfig()`; persisted to `~/.config/fcitx5/conf/voiceinput.conf` via `readAsIni` / `safeSaveAsIni`.
- The `quickphrase/` directory is vendored code from upstream Fcitx kept as a reference implementation. It is NOT wired into the root `CMakeLists.txt` and is not built — do not assume changes there have any effect on the produced addon.

Always skim `README.md` and this `AGENTS.md` file before larger edits.

---

### 2. Build, Clean, Install

Important: building and installing the addon typically requires dev libraries and sometimes root permissions.
Agents should ask the user to run builds when possible rather than executing them directly.

**Prerequisites (Debian/Ubuntu example)**

```bash
sudo apt install build-essential cmake ninja-build gettext pkg-config \
  libfcitx5core-dev libfcitx5utils-dev libfcitx5config-dev \
  libpulse-dev libcurl4-openssl-dev
```

**Preferred build commands (from repo root)**

- Fresh debug build via `Makefile` (recommended during development):

```bash
make          # fresh debug build into ./build via cmake + ninja
```

- Optimized release build (matches the AUR PKGBUILD):

```bash
make build-release
```

- Run tests (builds first if `./build` is absent):

```bash
make test
```

- Clean build directory:

```bash
make clean
```

- Install (requires root, installs into `/usr`):

```bash
make install
```

- Publish to AUR (bumps `pkgver` in `aur/PKGBUILD`, commits, and pushes — triggers `aur-publish.yml`):

```bash
make publish
```

**Alternative manual CMake build (without `Makefile`)**

```bash
mkdir -p build
cd build
cmake ..
make
```

**After installing**

```bash
fcitx5 -r   # restart Fcitx5 so it picks up the new addon
```

Agents should not assume `fcitx5` is available on the host; mention this to the user if suggesting runtime tests.

---

### 3. Current Implementation Status

The addon loads, registers a configurable activation hotkey (default `F12`), shows a status indicator, records audio in memory via PulseAudio, uploads the WAV to a Whisper-compatible HTTP endpoint, and commits the returned transcript to the focused input context. Before designing changes, read the source — do not assume anything beyond the documented state works.

**Implemented:**

- `src/audio_capture.{h,cpp}` — real PulseAudio capture using `pa_simple_*` on a **detached** worker thread. `start()` launches the worker, which opens an `S16LE / 16 kHz / mono` record stream and accumulates PCM into its own local buffer. Capture completion is **asynchronous and never joins the worker on the caller's thread** — this is deliberate: `pa_simple_read`/`pa_simple_new` can block indefinitely on a stalled/suspended source, and joining that on the Fcitx main thread previously froze the entire input method (all keystrokes ignored until `fcitx5 -r`). `finish(onResult)` requests stop and asks for the WAV-wrapped `std::vector<uint8_t>` (RIFF header + PCM payload) to be delivered to `onResult` once the worker exits; `cancel()` requests stop and discards. Both are non-blocking. `onResult` may run on the worker thread, so the module hops back to the main thread via the dispatcher. If a source genuinely wedges, the detached worker leaks (bounded) but the UI stays alive and the next recording still works.
- `src/capture_delivery.h` — pure, header-only `CaptureDelivery`: the stop flag + deliver-exactly-once state machine that decouples "worker produced the WAV" (`setResult`) from "module decided what to do" (`resolve(cb)`; non-null cb delivers, null discards, and it also raises the stop flag). Delivery happens once as soon as both sides have acted, in either order; the worker keeps the session alive via `shared_ptr` so it is safe to outlive `AudioCapture`. No PulseAudio/Fcitx deps. Unit-tested via `tests/capture_delivery_test.cpp`.
- `src/wav_header.h` — pure `buildWavHeader(pcmByteCount, sampleRate, channels, bitsPerSample)` returning the 44-byte RIFF/fmt/data header. Unit-tested via `tests/wav_header_test.cpp`.
- `src/history.{h,cpp}` — on-disk history for recovery, no Fcitx/libcurl deps (`std::filesystem` + `<fstream>`). Constructed with a directory, a max-entry count, and an injectable timestamp `StampFn` (defaults to local `YYYYmmdd-HHMMSS`; injection makes tests deterministic and lets them force collisions). One file per entry: successful transcripts as `<stamp>.txt`, failed recordings as `<stamp>.wav`, with a `-N` numeric suffix on same-stamp collisions. `saveTranscript` / `saveFailedAudio` write then `prune()` (deletes oldest beyond max); `listEntries()` returns newest-first `{path, kind}`; `latestTranscript()` / `latestFailedAudio()` pick the newest of a kind; `remove(path)` deletes one entry. The header exposes an inline `readFile()` helper so tests and the module read entries back without extra linkage. Unit-tested via `tests/history_test.cpp`. Note: the module's error path holds a copy of the WAV to save it, briefly doubling peak memory for one recording (~1.9 MB/min).
- `src/speech_recognizer.{h,cpp}` — async recognition client. The recognizer is built from a `RecognizerConfig` struct (`backend`, HTTP fields, and `tinyAsrModelDir`/`tinyAsrLanguage`/`tinyAsrThreads`). The optional local TinyASR backend (`VOICEINPUT_ENABLE_TINYASR`) lives in `src/tiny_asr_backend.{h,cpp}` plus `src/tiny_asr_json.h` and `src/wav_pcm.h`. `transcribe(wav, onResult, onError)` spawns a detached `std::thread` per request that POSTs the WAV via libcurl's easy + mime API. The request shape is chosen by the pure inline `buildRequestSpec()` helper: the Whisper ASR webservice backend uses multipart field `audio_file`; the OpenAI-compatible backend (speaches/OpenAI) uses field `file`, adds a `model` part and `response_format=text` (so the body stays plain text), when `prompt` is non-empty adds a `prompt` part, and, when `apiKey` is non-empty, an `Authorization: Bearer <key>` header. MIME `audio/wav`, 60s timeout. The static worker takes everything by value so the recognizer object can be destroyed while a request is in flight. `curl_global_init` is guarded by `std::once_flag`. The header also exposes an inline `trimTranscript()` helper (trailing-whitespace strip) so tests don't need to link libcurl. Unit-tested via `tests/speech_recognizer_test.cpp`.
- `src/voiceinput_config.h` — `VoiceInputConfig` declared via `FCITX_CONFIGURATION`, exposing: `ActivationKey` (`KeyListOption`, default `[F12]`), `CancelKey` (`KeyListOption`, default `[Escape]`), `ApiFormat` (`ApiFormat` enum via `FCITX_CONFIG_ENUM_NAME_WITH_I18N`, default `WhisperAsrWebservice`; `OpenAICompatible`, plus `TinyAsrLocal` only when built with `VOICEINPUT_ENABLE_TINYASR`), `Endpoint` (`Option<std::string>`, default `http://localhost:9000/asr?output=txt&encode=false`), `Model`, `ApiKey`, `Prompt`, `HistoryEnabled`, `HistorySize`, the recovery hotkeys `RetryKey` / `RecommitKey` / `HistoryKey`, and (when TinyASR is enabled) `TinyAsrModelDir` (default `/usr/share/tinyasr/models`), `TinyAsrLanguage` (`Auto`/`English`/`Bengali`), `TinyAsrThreads` (default `4`, 1–8). Header-only so `tests/voiceinput_config_test.cpp` exercises it without linking the full addon.
- `src/listen_session.h` — pure, header-only `ListenSession`: tracks which *job* (a listening session or a history retry) currently owns the indicator and the recording state, as a monotonically increasing generation plus a `listening_` flag. `beginListening()` / `beginRetry()` bump the generation and return it; `stopListening()` ends the recording but *keeps* the generation current (its transcript is still in flight); `abandon()` (cancel) bumps the generation so anything in flight goes stale; `isCurrent(gen)` / `currentGeneration()` let async callbacks ask whether they may still touch shared state. This exists because an STT result can land after the user already started a new recording: `onSpeechResult` used to clear the recording flag unconditionally, which desynced the module from `AudioCapture` (module idle, capture session still open) and wedged every later activation press on `AudioCapture::start()`'s "already recording" guard until `fcitx5 -r`. No PulseAudio/Fcitx deps. Unit-tested via `tests/listen_session_test.cpp`.
- `src/voiceinput-module.{h,cpp}` — constructs `audioCapture_` and `recognizer_` (built from `config_` via the file-local `makeRecognizer()` helper, which maps the `ApiFormat` enum to `RecognizerBackend`, including the optional local TinyASR backend) in the ctor; `reloadConfig()` reads `conf/voiceinput.conf` from the Fcitx config dir via `readAsIni`; `setConfig()` persists via `safeSaveAsIni` and rebuilds `recognizer_` via `makeRecognizer()` so endpoint/format/model/key changes take effect immediately (any in-flight request keeps its old config by value). `getConfig()` returns `&config_` so Fcitx's config tool can introspect the schema at runtime — no `configdesc/` file is installed. `startListening()` opens the capture (if `AudioCapture::start()` refuses, a stale session is dropped via `cancel()` and start is retried once, so a desync can never wedge the addon; only then is `"Audio capture busy"` shown) and calls `session_.beginListening()`; pressing the activation key while `session_.listening()` runs `finishRecording()`, which calls `session_.stopListening()`, captures `session_.currentGeneration()`, shows a "Transcribing…" indicator, and calls `audioCapture_->finish(cb)` where `cb` marshals the delivered WAV to the main thread via `dispatcher_.schedule(...)` and into `onCaptureComplete()`. `onCaptureComplete()` logs the byte count, hides the indicator on an empty buffer (capture produced nothing), otherwise hands the WAV to `recognizer_->transcribe(...)`, whose result/error callbacks are likewise wrapped with `dispatcher_.schedule(...)` so they hit the Fcitx main thread before reaching `onSpeechResult()` (which commits via `InputContext::commitString`). Every async callback carries the job generation it was issued under: committing and history-saving happen unconditionally (the user asked for that transcript), but anything that touches the indicator or the recording state is gated on `session_.isCurrent(gen)` so a late result can never steal a newer recording's UI. The cancel key while listening runs `cancel()`, which calls `audioCapture_->cancel()` to stop capture and discard the buffer and `session_.abandon()` to make the job's pending callbacks stale; the cancel key during the STT request has no effect (the user cannot cancel an in-flight upload — by design). Key matching uses `key().checkKeyList(config_.X.value())`, mirroring `quickphrase/quickphrase.cpp:84`. Recording state lives in `session_` (a `ListenSession`), not a bare `active_` bool.
  - History/recovery: the ctor and `setConfig()` also build `history_` via the file-local `makeHistory()` helper (resolves `~/.local/share/fcitx5/voiceinput/history` via `fcitx::StandardPaths`, or `fcitx::StandardPath` on Fcitx5 < 5.1.9 — the header is picked with `__has_include(<fcitx-utils/standardpaths.h>)` since Ubuntu 24.04/CI still ships 5.1.7; returns null when `HistoryEnabled` is false). `onSpeechResult()` saves the committed transcript via `saveTranscript`; the `onCaptureComplete` error path captures the WAV by value and calls `saveFailedAudio` before showing the transient error (now factored into the `showTransientError()` helper). Three `!session_.listening()` hotkeys drive recovery: `RetryKey` → `retryLast()` re-transcribes the newest `.wav` via the shared `retryEntry(path)` (which calls `session_.beginRetry()` so it owns the indicator and is superseded if the user starts recording) (on success: commit, save transcript, `history_->remove(path)`); `RecommitKey` → `recommitLast()` re-commits the newest `.txt`; `HistoryKey` → `openHistoryPicker()` builds a `fcitx::CommonCandidateList` of `HistoryCandidateWord`s (transcripts = ~40-char preview → commit; failed recordings = `[failed recording <stamp>]` → retry). While `pickerOpen_` is set, the key watcher drives the candidate list (digit select, arrows, Enter, page keys, Escape → `closePicker()`) and eats other keys so it stays modal.
- Root `CMakeLists.txt` — `pkg_check_modules(PULSEAUDIO REQUIRED libpulse-simple)`, `find_package(CURL REQUIRED)`, `enable_testing()`, `add_subdirectory(tests)`. `src/CMakeLists.txt` builds the addon from `voiceinput-module.cpp` + `speech_recognizer.cpp` + `audio_capture.cpp` + `history.cpp` and unconditionally links `CURL::libcurl`. (A shared `MODULE` links even with `history.cpp` missing — the symbols resolve at load time — so it must be in the source list or fcitx5 fails to load the addon.)

**Known correctness issues to fix when touching nearby code:**

- A wedged audio source still leaks one detached worker thread (by design — see `audio_capture` above). The "Transcribing…" indicator can then stay up indefinitely because the delivery never arrives; there is no capture-side watchdog/timeout to hide it.
- STT errors surface as a transient on-screen "Error: …" indicator (auto-hidden after ~3s) and a `FCITX_WARN`; a capture that produces nothing only logs "captured 0 bytes" and silently hides the indicator with no explanation to the user.
- The generation gating in `voiceinput-module.cpp` (passing `gen` into every async callback and checking `session_.isCurrent(gen)` before touching the indicator) is **not covered by any automated test** — `ListenSession` itself is, but the wiring needs a live `fcitx::Instance`. Verify it by hand after touching those callbacks: record, press the activation key to finish, press it again while "Transcribing…" is up, let the first transcript land, then confirm the indicator still reads "Listening…" and the next press finalizes normally.

Suggested next steps (rough order, to minimize churn):

1. Add a capture watchdog that hides the "Transcribing…" indicator (and shows a brief error) if a wedged source never delivers, and consider truly interruptible capture via the `pa_threaded_mainloop` async API so a stalled read can be unblocked instead of leaking the worker.
2. Decide whether to support cancelling an in-flight STT request (currently not supported by design — would require libcurl multi + a progress callback).

---

### 4. Tests, Linting, and Single-Test Runs

- CTest is enabled at the root `CMakeLists.txt`. Test sources live under `tests/`.
- Current coverage:
  - `tests/wav_header_test.cpp` exercises `src/wav_header.h` (magic bytes, sample rate, channels, bit depth, byte rate, block align, RIFF/data sizes).
  - `tests/wav_pcm_test.cpp` exercises `src/wav_pcm.h` (`wavToMonoFloat`: valid 16 kHz mono 16-bit WAV conversion, junk input, wrong sample rate, truncated data, odd byte count).
  - `tests/tiny_asr_json_test.cpp` exercises `src/tiny_asr_json.h` (TinyASR JSON `"text"` extraction, escapes, BMP/surrogate UTF-8, malformed/truncated `\u` escapes).
  - `tests/speech_recognizer_test.cpp` exercises `trimTranscript()` and `buildRequestSpec()` from `src/speech_recognizer.h` (trailing-whitespace stripping; and the backend request shape: Whisper uses field `audio_file` with no model/auth, OpenAI-compatible uses field `file` with model + `response_format=text`, sends a `prompt` part only when a prompt is set, and adds a Bearer header only when an API key is set). The test only includes the header — it does not link libcurl — so keep any new test-only helpers `inline` in the header.
  - `tests/voiceinput_config_test.cpp` exercises `VoiceInputConfig` defaults (`ActivationKey=F12`, `CancelKey=Escape`, `Format=WhisperAsrWebservice`, the documented endpoint URL, `Model=Systran/faster-whisper-small`, empty `ApiKey`, empty `Prompt`, `HistoryEnabled=true`, `HistorySize=50`, empty `RetryKey` / `RecommitKey` / `HistoryKey`) and a simple `RawConfig` round-trip for the endpoint. Links `Fcitx5::Core` + `Fcitx5::Utils`.
  - `tests/history_test.cpp` exercises `History` from `src/history.{h,cpp}` (save/read round-trips for transcripts and failed audio, newest-first ordering across kinds, prune-beyond-max deletes oldest, same-stamp collision suffixing, `latestTranscript` / `latestFailedAudio` selection, and `remove`). Uses an injected deterministic `StampFn` and a temp dir. Compiled with `src/history.cpp` — links nothing extra.
  - `tests/listen_session_test.cpp` exercises `ListenSession` from `src/listen_session.h` (fresh session is idle; `beginListening` starts listening and owns the UI; `stopListening` ends recording while keeping ownership; the regression case — a recording started while the previous transcript is in flight must survive that transcript landing; `abandon` stales the cancelled generation; `beginRetry` owns the UI without listening; a recording supersedes an in-flight retry; `currentGeneration` tracks the newest job). Header-only — links nothing extra.
  - `tests/capture_delivery_test.cpp` exercises `CaptureDelivery` from `src/capture_delivery.h` (stop flag set by `requestStop()` and `resolve()`; deliver in both `setResult`→`resolve` and `resolve`→`setResult` orders; discard on `resolve(nullptr)` in either order; deliver-exactly-once under repeated calls with first-result-wins; empty result still delivered; delivery still works after the owner drops its `shared_ptr`). Header-only — links nothing extra.
  - Pure-function tests like these should also be mutation-checked (briefly break the implementation, confirm the test fails, revert) per the global TDD guideline.
- PulseAudio capture, the libcurl POST, and the Fcitx5 addon path are still verified manually inside a running Fcitx5 session:
  - Make sure a Whisper-compatible server is reachable at the configured endpoint (default `http://localhost:9000/asr?output=txt&encode=false`).
  - Build and install the addon.
  - Restart Fcitx5 (`fcitx5 -r`).
  - (Optional) Open `fcitx5-configtool` → Addons → Voice Input → Configure to change the activation key, cancel key, or endpoint URL. Changes persist to `~/.config/fcitx5/conf/voiceinput.conf`.
  - Focus a text field, press the activation key (default F12), speak, press the activation key again. Also exercise the overlap case: press the activation key again while "Transcribing…" is shown, and confirm the earlier transcript is still committed while the new recording keeps running. Confirm the `FCITX_INFO` log shows a recorded byte count roughly equal to `44 + 32000 * seconds_spoken`. Within ~1–3s the transcript should be committed into the focused field. STT errors appear as `voiceinput: STT error: …` via `FCITX_WARN`. The cancel key (default Escape) during recording cancels and discards the buffer; the cancel key during an in-flight STT request has no effect.
- No `.clang-format` or static-analysis target is configured.

**Running tests**

```bash
cd build
ctest --output-on-failure        # all tests
ctest -R wav_header_test         # single test by name
```

When adding new tests, place them under `tests/`, register them in `tests/CMakeLists.txt`, and prefer naming that makes it easy to run a single test case (e.g., `ctest -R VoiceInput_*`).

---

### 5. Agent-Specific Workflow Rules

- Treat this `AGENTS.md` as the single source of truth for agent behavior in this repo.
- Ask the user to execute the build when you need to verify behavior, instead of unilaterally running build or install commands yourself.
- When you suggest running commands, prefer `make`, `make clean`, and `make install` from the repo root.
- Treat `quickphrase/` sources as upstream vendor code; avoid style churn or refactors there unless the change is clearly required.
- Prefer implementing new voice-input behavior under `src/`. New user-facing configuration options should be added to `VoiceInputConfig` in `src/voiceinput_config.h`; they are automatically surfaced in `fcitx5-configtool` and persisted to `~/.config/fcitx5/conf/voiceinput.conf`.
- Do not add new external dependencies without calling that out explicitly to the user and updating `CMakeLists.txt` and installation docs.

As of this revision there are no Cursor rules under `.cursor/rules/` or `.cursorrules`, and no GitHub Copilot instruction file at `.github/copilot-instructions.md`.

---

### 6. C++ Code Style and Conventions

The style is based on upstream Fcitx5 modules (see `quickphrase/*.cpp`) with a few project-local patterns (see `src/voiceinput-module.*`).
Match the existing surrounding code rather than enforcing a new global style.

**Language and general guidelines**

- Use C++20 (`CMAKE_CXX_STANDARD 20`).
- Prefer RAII and smart pointers (`std::unique_ptr`, `std::vector`) over raw `new`/`delete`.
- Avoid exceptions for normal control flow; many Fcitx APIs are not exception-aware.
- Keep translation and UI strings wrapped in `fcitx-utils/i18n.h` macros (`_()`).

**Includes and headers**

- Use `#pragma once` for include guards in new project headers (consistent with `src/*.h`).
- Order includes roughly as:
  - Matching header (for `.cpp` files).
  - Fcitx headers.
  - Standard library headers.
  - Local project headers.
- In `quickphrase/`, keep the existing `#ifndef/#define` guard pattern; do not convert those files to `#pragma once`.

**Namespaces and ownership**

- Fcitx core types live in namespace `fcitx`.
- The `QuickPhrase`-related classes live fully inside `namespace fcitx { ... }`.
- The voice-input module currently declares `VoiceInputModule`, `SpeechRecognizer`, and `AudioCapture` in the global namespace. Only the `VoiceInputModuleFactory` lives inside `namespace fcitx { ... }`. Keep new related types consistent with that choice unless you perform a coordinated refactor.
- For addon classes, inherit from `fcitx::AddonInstance` and register them using `FCITX_ADDON_FACTORY_V2` as shown in `voiceinput-module.cpp` and `quickphrase.cpp`.

**Naming conventions**

- Types: `PascalCase` (`VoiceInputModule`, `SpeechRecognizer`, `AudioCapture`).
- Methods and functions: `camelCase` starting with a lowercase letter (`startListening`, `onSpeechResult`, `registerEventWatchers`).
- Member variables: `snake_case` with a trailing underscore (`instance_`, `eventHandlers_`, `active_`).
- Boolean members: name them descriptively (`active_`, `enabled_`), not negated (`!inactive`).
- Configuration structs in Fcitx often use `PascalCase` type names and members aligned with option names (see `QuickPhraseConfig`).

**Formatting**

- Indentation in upstream Fcitx code is four spaces; new code in this repo should follow that where it touches or extends Fcitx-style files.
- Braces generally stay on the same line as the control statement or function name.
- Prefer early returns for invalid states or null pointers (as seen in `VoiceInputModule::onSpeechResult`).
- Keep lines reasonably short; wrap long argument lists vertically, aligning continuation lines under the first argument where practical.
- Do not introduce tabs; stick to spaces.

**Error handling and robustness**

- Do not crash inside Fcitx event handlers; always validate pointers and state.
- Follow the `SpeechRecognizer::ErrorCB` pattern for reporting recognition failures; a good default is to hide the indicator and keep the input context usable.
- When committing text to the input context, always check that an input context is available:

```cpp
if (auto *ic = instance_->inputContextManager().mostRecentInputContext()) {
    ic->commitString(text);
}
```

- Use `filter()`, `accept()`, and `filterAndAccept()` on `KeyEvent` objects carefully so keys are not leaked to other handlers when the addon has claimed them.
- Treat `quickphrase` providers as a reference implementation for more complex event sequences and UI updates.

---

### 7. Fcitx-Specific Patterns to Follow

- Register key-event watchers via `Instance::watchEvent`, with appropriate `EventWatcherPhase`.
- For features that maintain per-input-context state, use `InputContextProperty` and factories, as in `QuickPhraseState`.
- Use `InputContext::inputPanel()` and `updateUserInterface(UserInterfaceComponent::InputPanel)` when showing candidate lists or preedit text.
- For simple status indicators, follow the pattern in `VoiceInputModule::showIndicator` and `hideIndicator`, using `fcitx::SimpleAction` in the `StatusArea`.

---

### 8. When Editing or Adding Files

- Stick to ASCII in source files unless you have a specific reason to use non-ASCII and the surrounding file already does so.
- Add SPDX-style license headers only if you are aligning with existing upstream practice and the file currently uses such a header.
- Prefer small, focused changes over large refactors, especially inside `quickphrase/`.
- When adding new functionality, update `README.md` or `docs/README.md` if user-visible behavior changes.
- Coordinate changes in `CMakeLists.txt` (root and `src/` or `quickphrase/`) so new sources and dependencies are correctly built and installed.

If you are unsure whether a change might affect the running desktop environment (e.g., Fcitx input behavior), explain the impact to the user and suggest a manual test plan instead of guessing.

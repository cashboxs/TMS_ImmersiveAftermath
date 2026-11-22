#include "IMShared.h"
#include "SKSEMenuFramework.h"
#include "RE/I/ID.h"
#include "SKSE/API.h"
#include "SKSE/Events.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cctype>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_set>
#include <vector>
#include <mmsystem.h>

#include <spdlog/spdlog.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <nlohmann/json.hpp>

using namespace std::literals;


namespace TMS::IM {
namespace BathDialogue
    {
        struct Line
        {
            std::string id;
            std::string voicePath;
            std::string subtitle;
            float durationSeconds{ 4.0f };
            bool voiceReady{ false };
        };

        std::mutex gMutex;
        std::vector<Line> gLines;
        std::size_t gVoiceReadyCount{ 0 };
        std::size_t gDurationReadyCount{ 0 };
        float gSceneDurationSeconds{ 0.0f };
        constexpr float kDialogueGapSeconds = 1.25f;

        enum class SequenceState : std::uint8_t
        {
            kIdle = 0,
            kRunning,
            kCompleted
        };

        std::mutex gSequenceMutex;
        SequenceState gSequenceState{ SequenceState::kIdle };
        std::uint64_t gSequenceGeneration{ 0 };

        std::string Trim(std::string value)
        {
            while (!value.empty() && (value.front() == ' ' || value.front() == '\t' || value.front() == '\r' || value.front() == '\n')) {
                value.erase(value.begin());
            }
            while (!value.empty() && (value.back() == ' ' || value.back() == '\t' || value.back() == '\r' || value.back() == '\n')) {
                value.pop_back();
            }
            return value;
        }

        bool IsValidDialogueID(std::string_view a_id)
        {
            if (a_id.empty() || a_id.size() > 128) {
                return false;
            }
            for (const unsigned char ch : a_id) {
                if (!(std::isalnum(ch) || ch == '_' || ch == '-' || ch == '.')) {
                    return false;
                }
            }
            return a_id != "." && a_id != "..";
        }

        std::string BuildVoicePath(std::string_view a_id)
        {
            return fmt::format("{}\\{}.fuz", kBathVoiceRelativeFolder, a_id);
        }

        std::filesystem::path BuildVoiceDiskPath(std::string_view a_id)
        {
            return GameRelativePath(fmt::format("Data/Sound/{}/{}.fuz", kBathVoiceRelativeFolder, a_id));
        }

        static std::uint16_t ReadU16LE(const std::uint8_t* a_data)
        {
            return static_cast<std::uint16_t>(a_data[0]) |
                   (static_cast<std::uint16_t>(a_data[1]) << 8);
        }

        static std::uint32_t ReadU32LE(const std::uint8_t* a_data)
        {
            return static_cast<std::uint32_t>(a_data[0]) |
                   (static_cast<std::uint32_t>(a_data[1]) << 8) |
                   (static_cast<std::uint32_t>(a_data[2]) << 16) |
                   (static_cast<std::uint32_t>(a_data[3]) << 24);
        }

        bool ReadFuzDuration(const std::filesystem::path& a_path, float& a_durationSeconds, std::string& a_error)
        {
            a_durationSeconds = 0.0f;

            std::error_code ec;
            const auto fileSize = std::filesystem::file_size(a_path, ec);
            if (ec) {
                a_error = ec.message();
                return false;
            }
            if (fileSize < 24) {
                a_error = "file too small";
                return false;
            }

            std::ifstream input(a_path, std::ios::binary);
            if (!input.is_open()) {
                a_error = "file open failed";
                return false;
            }

            const auto readExact = [&](void* a_buffer, std::size_t a_size) -> bool {
                input.read(static_cast<char*>(a_buffer), static_cast<std::streamsize>(a_size));
                return input.good() || input.gcount() == static_cast<std::streamsize>(a_size);
            };
            const auto seek = [&](std::uint64_t a_offset) -> bool {
                input.clear();
                input.seekg(static_cast<std::streamoff>(a_offset), std::ios::beg);
                return input.good();
            };

            std::array<std::uint8_t, 12> fuzHeader{};
            if (!readExact(fuzHeader.data(), fuzHeader.size()) ||
                fuzHeader[0] != 'F' || fuzHeader[1] != 'U' || fuzHeader[2] != 'Z' || fuzHeader[3] != 'E') {
                a_error = "missing FUZE header";
                return false;
            }

            const auto lipSize = ReadU32LE(fuzHeader.data() + 8);
            const std::uint64_t audioOffset = 12ULL + static_cast<std::uint64_t>(lipSize);
            if (audioOffset > fileSize || fileSize - audioOffset < 12 || !seek(audioOffset)) {
                a_error = "invalid FUZ lip size";
                return false;
            }

            std::array<std::uint8_t, 12> riffHeader{};
            if (!readExact(riffHeader.data(), riffHeader.size()) ||
                riffHeader[0] != 'R' || riffHeader[1] != 'I' || riffHeader[2] != 'F' || riffHeader[3] != 'F' ||
                riffHeader[8] != 'X' || riffHeader[9] != 'W' || riffHeader[10] != 'M' || riffHeader[11] != 'A') {
                a_error = "embedded stream is not RIFF/XWMA";
                return false;
            }

            const std::uint64_t riffPayloadSize = ReadU32LE(riffHeader.data() + 4);
            const std::uint64_t riffEnd = audioOffset + 8ULL + riffPayloadSize;
            if (riffPayloadSize < 4 || riffEnd > fileSize) {
                a_error = "invalid embedded RIFF size";
                return false;
            }

            std::uint16_t formatTag = 0;
            std::uint16_t channels = 0;
            std::uint32_t sampleRate = 0;
            std::uint32_t averageBytesPerSecond = 0;
            std::uint16_t bitsPerSample = 0;
            std::uint32_t decodedBytes = 0;
            std::uint32_t encodedDataBytes = 0;
            bool hasFmt = false;
            bool hasDpds = false;
            bool hasData = false;

            std::uint64_t position = audioOffset + 12;
            while (position + 8 <= riffEnd) {
                if (!seek(position)) {
                    a_error = "failed to seek XWMA chunk";
                    return false;
                }

                std::array<std::uint8_t, 8> chunkHeader{};
                if (!readExact(chunkHeader.data(), chunkHeader.size())) {
                    a_error = "failed to read XWMA chunk";
                    return false;
                }

                const auto chunkSize = ReadU32LE(chunkHeader.data() + 4);
                const std::uint64_t bodyOffset = position + 8;
                const std::uint64_t paddedSize = static_cast<std::uint64_t>(chunkSize) + (chunkSize & 1U);
                if (bodyOffset > riffEnd || paddedSize > riffEnd - bodyOffset) {
                    a_error = "XWMA chunk outside RIFF";
                    return false;
                }

                const bool isFmt = chunkHeader[0] == 'f' && chunkHeader[1] == 'm' && chunkHeader[2] == 't' && chunkHeader[3] == ' ';
                const bool isDpds = chunkHeader[0] == 'd' && chunkHeader[1] == 'p' && chunkHeader[2] == 'd' && chunkHeader[3] == 's';
                const bool isData = chunkHeader[0] == 'd' && chunkHeader[1] == 'a' && chunkHeader[2] == 't' && chunkHeader[3] == 'a';

                if (isFmt) {
                    if (chunkSize < 16 || !seek(bodyOffset)) {
                        a_error = "invalid XWMA fmt chunk";
                        return false;
                    }
                    std::array<std::uint8_t, 16> fmtBytes{};
                    if (!readExact(fmtBytes.data(), fmtBytes.size())) {
                        a_error = "failed to read XWMA fmt chunk";
                        return false;
                    }
                    formatTag = ReadU16LE(fmtBytes.data());
                    channels = ReadU16LE(fmtBytes.data() + 2);
                    sampleRate = ReadU32LE(fmtBytes.data() + 4);
                    averageBytesPerSecond = ReadU32LE(fmtBytes.data() + 8);
                    bitsPerSample = ReadU16LE(fmtBytes.data() + 14);
                    hasFmt = true;
                } else if (isDpds && chunkSize >= 4) {
                    const auto completeBytes = chunkSize - (chunkSize % 4);
                    const auto lastEntryOffset = bodyOffset + static_cast<std::uint64_t>(completeBytes) - 4;
                    if (!seek(lastEntryOffset)) {
                        a_error = "failed to seek XWMA dpds";
                        return false;
                    }
                    std::array<std::uint8_t, 4> dpds{};
                    if (!readExact(dpds.data(), dpds.size())) {
                        a_error = "failed to read XWMA dpds";
                        return false;
                    }
                    decodedBytes = ReadU32LE(dpds.data());
                    hasDpds = decodedBytes > 0;
                } else if (isData) {
                    encodedDataBytes = chunkSize;
                    hasData = chunkSize > 0;
                }

                position = bodyOffset + paddedSize;
            }

            if (!hasFmt || channels == 0 || sampleRate == 0) {
                a_error = "XWMA format data missing";
                return false;
            }

            std::uint16_t decodedBitsPerSample = bitsPerSample;
            if (decodedBitsPerSample == 0 && (formatTag == 0x0161 || formatTag == 0x0162)) {
                decodedBitsPerSample = 16;
            }

            double duration = 0.0;
            if (hasDpds && decodedBitsPerSample > 0 && (decodedBitsPerSample % 8) == 0) {
                const std::uint64_t decodedBytesPerSecond =
                    static_cast<std::uint64_t>(sampleRate) * channels * (decodedBitsPerSample / 8);
                if (decodedBytesPerSecond > 0) {
                    duration = static_cast<double>(decodedBytes) / static_cast<double>(decodedBytesPerSecond);
                }
            }
            if ((!std::isfinite(duration) || duration <= 0.0) && hasData && averageBytesPerSecond > 0) {
                duration = static_cast<double>(encodedDataBytes) / static_cast<double>(averageBytesPerSecond);
            }
            if (!std::isfinite(duration) || duration <= 0.0 || duration > 3600.0) {
                a_error = "unable to determine XWMA duration";
                return false;
            }

            a_durationSeconds = static_cast<float>(duration);
            return true;
        }

        float EstimateSubtitleDuration(std::string_view a_text)
        {
            if (a_text.empty()) {
                return 4.0f;
            }
            return std::clamp(2.5f + static_cast<float>(a_text.size()) * 0.035f, 3.0f, 12.0f);
        }

        bool Load()
        {
            const auto path = GameRelativePath(kBathDialogueRelativePath);
            std::ifstream input(path, std::ios::binary);
            if (!input.is_open()) {
                std::scoped_lock lock(gMutex);
                gLines.clear();
                gVoiceReadyCount = 0;
                gDurationReadyCount = 0;
                gSceneDurationSeconds = 0.0f;
                spdlog::warn("Bath dialogue JSON not found: '{}'", path.string());
                return false;
            }

            try {
                nlohmann::json root;
                input >> root;

                if (!root.is_object() || !root.contains("bath") || !root["bath"].is_array()) {
                    throw std::runtime_error("root must contain a 'bath' array");
                }

                std::vector<Line> loaded;
                std::unordered_set<std::string> seenIDs;
                std::size_t voiceReadyCount = 0;
                std::size_t durationReadyCount = 0;
                std::size_t index = 0;
                for (const auto& entry : root["bath"]) {
                    ++index;
                    if (!entry.is_object()) {
                        spdlog::warn("Bath dialogue ignored entry {}: expected object", index);
                        continue;
                    }

                    const auto idIt = entry.find("id");
                    const auto textIt = entry.find("text");
                    if (idIt == entry.end() || !idIt->is_string() || textIt == entry.end() || !textIt->is_string()) {
                        spdlog::warn("Bath dialogue ignored entry {}: expected string id + text", index);
                        continue;
                    }

                    Line line;
                    line.id = Trim(idIt->get<std::string>());
                    line.subtitle = Trim(textIt->get<std::string>());
                    if (!IsValidDialogueID(line.id)) {
                        spdlog::warn("Bath dialogue ignored entry {}: invalid id='{}'", index, line.id);
                        continue;
                    }
                    if (line.subtitle.empty()) {
                        spdlog::warn("Bath dialogue ignored id='{}': empty text", line.id);
                        continue;
                    }
                    if (!seenIDs.insert(line.id).second) {
                        spdlog::warn("Bath dialogue ignored duplicate id='{}'", line.id);
                        continue;
                    }

                    line.voicePath = BuildVoicePath(line.id);
                    const auto voiceDiskPath = BuildVoiceDiskPath(line.id);
                    std::string durationError;
                    if (std::filesystem::exists(voiceDiskPath)) {
                        line.voiceReady = true;
                        ++voiceReadyCount;
                        if (ReadFuzDuration(voiceDiskPath, line.durationSeconds, durationError)) {
                            ++durationReadyCount;
                        } else {
                            line.durationSeconds = EstimateSubtitleDuration(line.subtitle);
                            spdlog::warn(
                                "Bath voice duration fallback id='{}' file='{}' reason='{}' duration={:.2f}",
                                line.id, voiceDiskPath.string(), durationError, line.durationSeconds);
                        }
                    } else {
                        line.voiceReady = false;
                        line.durationSeconds = EstimateSubtitleDuration(line.subtitle);
                        spdlog::warn("Bath voice missing id='{}' expected='{}'", line.id, voiceDiskPath.string());
                    }

                    loaded.push_back(std::move(line));
                }

                const auto loadedCount = loaded.size();
                float sceneDurationSeconds = 0.0f;
                for (const auto& line : loaded) {
                    sceneDurationSeconds += std::max(0.5f, line.durationSeconds);
                }
                if (loadedCount > 1) {
                    sceneDurationSeconds += kDialogueGapSeconds * static_cast<float>(loadedCount - 1);
                }
                {
                    std::scoped_lock lock(gMutex);
                    gLines = std::move(loaded);
                    gVoiceReadyCount = voiceReadyCount;
                    gDurationReadyCount = durationReadyCount;
                    gSceneDurationSeconds = sceneDurationSeconds;
                }
                spdlog::info(
                    "Bath dialogue loaded: lines={} voices={}/{} durations={}/{} scene={:.1f}s file='{}'",
                    loadedCount, voiceReadyCount, loadedCount, durationReadyCount, loadedCount,
                    sceneDurationSeconds, path.string());
                return loadedCount > 0;
            } catch (const std::exception& e) {
                std::scoped_lock lock(gMutex);
                gLines.clear();
                gVoiceReadyCount = 0;
                gDurationReadyCount = 0;
                gSceneDurationSeconds = 0.0f;
                spdlog::error("Bath dialogue JSON parse failed: '{}' error='{}'", path.string(), e.what());
                return false;
            }
        }

        
        
        std::mutex gBathWavMutex;
        bool gBathWavOpen{ false };

        bool WavFileAvailable()
        {
            std::error_code ec;
            return std::filesystem::is_regular_file(GameRelativePath(kBathWavRelativePath), ec);
        }

        void StopBathWav()
        {
            std::scoped_lock lock(gBathWavMutex);
            if (!gBathWavOpen) {
                return;
            }
            mciSendStringW(L"stop TMSIMBathMusic", nullptr, 0, nullptr);
            mciSendStringW(L"close TMSIMBathMusic", nullptr, 0, nullptr);
            gBathWavOpen = false;
            spdlog::debug("Bath WAV stopped");
        }

        bool PlayBathWav()
        {
            if (!Settings::gVoiceEnabled.load()) {
                spdlog::debug("Bath WAV skipped: bath voice disabled");
                return false;
            }
            const auto audioFile = GameRelativePath(kBathWavRelativePath);
            std::error_code ec;
            if (!std::filesystem::is_regular_file(audioFile, ec)) {
                spdlog::warn("Bath WAV missing: '{}'", audioFile.string());
                return false;
            }
            
            const std::wstring filename = std::filesystem::absolute(audioFile, ec).wstring();
            if (ec || filename.find(L'"') != std::wstring::npos) {
                spdlog::warn("Bath WAV invalid path: '{}'", audioFile.string());
                return false;
            }
            std::scoped_lock lock(gBathWavMutex);
            if (gBathWavOpen) {
                mciSendStringW(L"stop TMSIMBathMusic", nullptr, 0, nullptr);
                mciSendStringW(L"close TMSIMBathMusic", nullptr, 0, nullptr);
                gBathWavOpen = false;
            }
            const std::wstring command = L"open \"" + filename + L"\" type waveaudio alias TMSIMBathMusic";
            const MCIERROR openResult = mciSendStringW(command.c_str(), nullptr, 0, nullptr);
            if (openResult != 0) {
                spdlog::warn("Bath WAV open failed: '{}' MCI={}", audioFile.string(), openResult);
                return false;
            }
            gBathWavOpen = true;
            const MCIERROR playResult = mciSendStringW(L"play TMSIMBathMusic from 0", nullptr, 0, nullptr);
            if (playResult != 0) {
                mciSendStringW(L"close TMSIMBathMusic", nullptr, 0, nullptr);
                gBathWavOpen = false;
                spdlog::warn("Bath WAV play failed: MCI={}", playResult);
                return false;
            }
            spdlog::info("Bath WAV started: '{}' (no lip sync, no subtitles)", audioFile.string());
            return true;
        }

        struct VoiceGuardState
        {
            RE::ActorHandle actorHandle;
            float originalTimer{ -1.0f };
            float appliedTimer{ -1.0f };
            std::uint64_t generation{ 0 };
        };

        std::mutex gVoiceMutex;
        VoiceGuardState gVoiceGuard;
        std::uint64_t gVoiceGeneration{ 0 };

        static void CompileAndRunImpl(
            RE::Script* a_script,
            RE::ScriptCompiler* a_compiler,
            RE::COMPILER_NAME a_name,
            RE::TESObjectREFR* a_target)
        {
            using func_t = decltype(CompileAndRunImpl);
            static REL::Relocation<func_t> function{
                REL::RelocationID(
                    21416,
                    REL::Module::get().version().patch() < 1130 ? 21890 : 441582)
            };
            function(a_script, a_compiler, a_name, a_target);
        }

        static void CompileAndRun(RE::Script* a_script, RE::TESObjectREFR* a_target)
        {
            if (!a_script) {
                return;
            }
            RE::ScriptCompiler compiler;
            CompileAndRunImpl(
                a_script,
                std::addressof(compiler),
                RE::COMPILER_NAME::kSystemWindowCompiler,
                a_target);
        }

        void ReleaseVoiceGuard(std::uint64_t a_generation)
        {
            std::scoped_lock lock(gVoiceMutex);
            if (gVoiceGuard.generation != a_generation) {
                return;
            }

            auto actorPtr = gVoiceGuard.actorHandle.get();
            if (actorPtr) {
                auto* actor = actorPtr.get();
                if (actor) {
                    auto& timer = actor->GetActorRuntimeData().voiceTimer;
                    if (std::isfinite(timer) && std::isfinite(gVoiceGuard.appliedTimer) &&
                        std::fabs(timer - gVoiceGuard.appliedTimer) <= 0.001f) {
                        timer = gVoiceGuard.originalTimer;
                    }
                }
            }
            gVoiceGuard = {};
        }

        void ArmVoiceGuard(RE::Actor* a_speaker, float a_duration)
        {
            if (!a_speaker || !std::isfinite(a_duration) || a_duration <= 0.0f) {
                return;
            }

            auto& timer = a_speaker->GetActorRuntimeData().voiceTimer;
            const float before = std::isfinite(timer) ? timer : -1.0f;
            const float requested = a_duration + 0.25f;

            std::uint64_t generation = 0;
            {
                std::scoped_lock lock(gVoiceMutex);
                generation = ++gVoiceGeneration;
                if (generation == 0) {
                    generation = ++gVoiceGeneration;
                }

                gVoiceGuard = {};
                gVoiceGuard.actorHandle = a_speaker->GetHandle();
                gVoiceGuard.originalTimer = before;
                gVoiceGuard.generation = generation;

                if (before <= 0.05f) {
                    timer = requested;
                    gVoiceGuard.appliedTimer = requested;
                }
            }

            std::thread([generation, a_duration]() {
                std::this_thread::sleep_for(std::chrono::duration<float>(a_duration + 0.30f));
                if (auto* task = SKSE::GetTaskInterface()) {
                    task->AddTask([generation]() { ReleaseVoiceGuard(generation); });
                }
            }).detach();
        }

        void StopVoice()
        {
            std::uint64_t generation = 0;
            {
                std::scoped_lock lock(gVoiceMutex);
                generation = gVoiceGuard.generation;
            }
            if (generation != 0) {
                ReleaseVoiceGuard(generation);
            }
        }

        bool PlayVoiceNow(RE::Actor* a_speaker, const Line& a_line)
        {
            if (!Settings::gVoiceEnabled.load() || !a_speaker || !a_line.voiceReady) {
                return false;
            }

            a_speaker->PauseCurrentDialogue();

            auto* factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::Script>();
            auto* script = factory ? factory->Create() : nullptr;
            if (!script) {
                spdlog::error("Bath voice failed: could not create console script id='{}' path='{}'", a_line.id, a_line.voicePath);
                return false;
            }

            script->SetCommand("SpeakSound \"" + a_line.voicePath + "\"");
            CompileAndRun(script, a_speaker);
            delete script;

            ArmVoiceGuard(a_speaker, a_line.durationSeconds);
            if (Settings::gDebugLogging.load()) {
                spdlog::debug(
                    "Bath voice started actor={:08X} id='{}' path='{}' duration={:.2f}s",
                    a_speaker->GetFormID(), a_line.id, a_line.voicePath, a_line.durationSeconds);
            }
            return true;
        }

        bool IsSequenceGenerationCurrent(std::uint64_t a_generation)
        {
            std::scoped_lock lock(gSequenceMutex);
            return gSequenceState == SequenceState::kRunning && gSequenceGeneration == a_generation;
        }

        void FinishSequence(std::uint64_t a_generation)
        {
            std::scoped_lock lock(gSequenceMutex);
            if (gSequenceGeneration != a_generation || gSequenceState != SequenceState::kRunning) {
                return;
            }
            gSequenceState = SequenceState::kCompleted;
            spdlog::info("Bath sequence completed");
            if (Settings::gDebugLogging.load()) {
                spdlog::debug("Bath sequence completed generation={}", a_generation);
            }
        }

        void AbortSequence(std::uint64_t a_generation, std::string_view a_reason)
        {
            {
                std::scoped_lock lock(gSequenceMutex);
                if (gSequenceGeneration != a_generation || gSequenceState != SequenceState::kRunning) {
                    return;
                }
                gSequenceState = SequenceState::kCompleted;
            }
            SubtitleUI::Hide("BathAbort");
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([]() { StopVoice(); });
            }
            spdlog::warn("Bath sequence aborted: reason='{}'", a_reason);
            if (Settings::gDebugLogging.load()) {
                spdlog::debug("Bath sequence aborted generation={}", a_generation);
            }
        }

        bool Play(RE::Actor* a_speaker)
        {
            if (!a_speaker) {
                return false;
            }

            if (Settings::gUseBathWav.load()) {
                
                return PlayBathWav();
            }

            if (!Settings::gSubtitleEnabled.load() && !Settings::gVoiceEnabled.load()) {
                spdlog::debug("Bath dialogue skipped: subtitle and voice are both disabled");
                return false;
            }

            std::vector<Line> sequence;
            {
                std::scoped_lock lock(gMutex);
                if (gLines.empty()) {
                    spdlog::warn("Bath dialogue skipped: no lines loaded");
                    return false;
                }
                sequence = gLines;
            }

            std::uint64_t generation = 0;
            {
                std::scoped_lock lock(gSequenceMutex);
                if (gSequenceState == SequenceState::kRunning) {
                    return true;
                }
                if (gSequenceState == SequenceState::kCompleted) {
                    return false;
                }

                generation = ++gSequenceGeneration;
                if (generation == 0) {
                    generation = ++gSequenceGeneration;
                }
                gSequenceState = SequenceState::kRunning;
            }

            const auto actorHandle = a_speaker->GetHandle();
            float sceneDuration = 0.0f;
            for (const auto& line : sequence) {
                sceneDuration += std::max(0.5f, line.durationSeconds);
            }
            if (sequence.size() > 1) {
                sceneDuration += kDialogueGapSeconds * static_cast<float>(sequence.size() - 1);
            }
            spdlog::info(
                "Bath sequence started: actor={:08X} lines={} duration={:.1f}s",
                a_speaker->GetFormID(), sequence.size(), sceneDuration);
            if (Settings::gDebugLogging.load()) {
                spdlog::debug("Bath sequence generation={} gap={:.2f}s", generation, kDialogueGapSeconds);
            }

            std::thread([actorHandle, generation, sequence = std::move(sequence)]() mutable {
                for (std::size_t index = 0; index < sequence.size(); ++index) {
                    if (!IsSequenceGenerationCurrent(generation)) {
                        spdlog::debug("Bath dialogue sequence cancelled generation={} before line={}", generation, index + 1);
                        return;
                    }

                    const Line line = sequence[index];
                    if (auto* task = SKSE::GetTaskInterface()) {
                        task->AddTask([actorHandle, generation, line, index, total = sequence.size()]() {
                            if (!IsSequenceGenerationCurrent(generation)) {
                                return;
                            }

                            auto actorPtr = actorHandle.get();
                            if (!actorPtr) {
                                AbortSequence(generation, "actor handle lost");
                                return;
                            }
                            auto* actor = actorPtr.get();
                            if (!actor) {
                                AbortSequence(generation, "actor unavailable");
                                return;
                            }

                            const bool subtitle = SubtitleUI::Show(actor, line.subtitle, line.durationSeconds);
                            const bool voice = PlayVoiceNow(actor, line);
                            spdlog::info(
                                "Bath line {}/{}: id='{}' subtitle={} voice={} duration={:.2f}s",
                                index + 1, total, line.id, subtitle, voice, line.durationSeconds);
                            if (Settings::gDebugLogging.load()) {
                                spdlog::debug(
                                    "Bath line detail: actor={:08X} id='{}' path='{}'",
                                    actor->GetFormID(), line.id, line.voicePath);
                            }
                        });
                    } else {
                        AbortSequence(generation, "SKSE task interface unavailable");
                        return;
                    }

                    const bool hasNextLine = (index + 1) < sequence.size();
                    const float waitSeconds = std::max(0.5f, line.durationSeconds) + (hasNextLine ? kDialogueGapSeconds : 0.0f);
                    constexpr auto kPoll = std::chrono::milliseconds(100);
                    auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::duration<float>(waitSeconds));
                    while (remaining.count() > 0) {
                        if (!IsSequenceGenerationCurrent(generation)) {
                            spdlog::debug("Bath dialogue sequence cancelled generation={} after line={}", generation, index + 1);
                            return;
                        }
                        const auto sleepFor = std::min(remaining, kPoll);
                        std::this_thread::sleep_for(sleepFor);
                        remaining -= sleepFor;
                    }
                }

                FinishSequence(generation);
            }).detach();

            return true;
        }

        void Stop()
        {
            std::uint64_t cancelledGeneration = 0;
            SequenceState previousState = SequenceState::kIdle;
            {
                std::scoped_lock lock(gSequenceMutex);
                cancelledGeneration = gSequenceGeneration;
                previousState = gSequenceState;
                ++gSequenceGeneration;
                if (gSequenceGeneration == 0) {
                    ++gSequenceGeneration;
                }
                gSequenceState = SequenceState::kIdle;
            }

            SubtitleUI::Hide("BathStop");
            StopVoice();
            StopBathWav();
            if (previousState == SequenceState::kRunning) {
                spdlog::info("Bath sequence stopped");
            }
            if (Settings::gDebugLogging.load() && previousState != SequenceState::kIdle) {
                spdlog::debug("Bath sequence reset previousGeneration={} previousState={}",
                    cancelledGeneration, static_cast<int>(previousState));
            }
        }

        std::size_t Count()
        {
            std::scoped_lock lock(gMutex);
            return gLines.size();
        }

        std::size_t VoiceReadyCount()
        {
            std::scoped_lock lock(gMutex);
            return gVoiceReadyCount;
        }

        std::size_t DurationReadyCount()
        {
            std::scoped_lock lock(gMutex);
            return gDurationReadyCount;
        }

        float SceneDurationSeconds()
        {
            std::scoped_lock lock(gMutex);
            return gSceneDurationSeconds;
        }
    }
}

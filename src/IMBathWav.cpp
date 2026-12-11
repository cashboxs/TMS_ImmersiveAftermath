#include "IMShared.h"
#include "IMBathWav.h"
#include <mmsystem.h>
#include <condition_variable>
#include <cwchar>
#include <future>
#include <optional>
#include <thread>
#include <utility>

namespace TMS::IM::BathDialogue {
    namespace {
        using Clock = std::chrono::steady_clock;
        using namespace std::chrono_literals;
        constexpr auto kPoll = 250ms;
        constexpr auto kAlias = L"TMSIMBathMusic";

        class WavOwner {
        public:
            WavOwner() : worker_([this](std::stop_token stop) { Run(stop); }) {}
            ~WavOwner() {
                worker_.request_stop();
                cv_.notify_all();
                worker_.join();
            }
            bool Play() { return Submit(true); }
            void Stop() { (void)Submit(false); }

        private:
            bool Submit(bool play) {
                std::scoped_lock serial(submitMutex_);
                std::packaged_task<bool()> request([this, play] {
                    if (play) return Start();
                    Close("requested");
                    return true;
                });
                auto result = request.get_future();
                {
                    std::scoped_lock lock(queueMutex_);
                    pending_.emplace(std::move(request));
                }
                cv_.notify_one();
                return result.get();
            }

            static void PumpMessages() {
                MSG message{};
                while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                    ::TranslateMessage(&message);
                    ::DispatchMessageW(&message);
                }
            }

            void Run(std::stop_token stop) {
                PumpMessages();
                while (!stop.stop_requested()) {
                    std::optional<std::packaged_task<bool()>> request;
                    {
                        std::unique_lock lock(queueMutex_);
                        const auto ready = [&] { return stop.stop_requested() || pending_.has_value(); };
                        if (open_) cv_.wait_for(lock, kPoll, ready);
                        else cv_.wait(lock, ready);
                        if (stop.stop_requested()) break;
                        if (pending_) {
                            request.emplace(std::move(*pending_));
                            pending_.reset();
                        }
                    }
                    PumpMessages();
                    if (request) (*request)();
                    Poll();
                }
                Close("worker shutdown");
            }

            static MCIERROR Command(const wchar_t* command) {
                return mciSendStringW(command, nullptr, 0, nullptr);
            }
            static MCIERROR Mode(wchar_t (&mode)[64]) {
                return mciSendStringW(L"status TMSIMBathMusic mode", mode, 64, nullptr);
            }
            static bool Missing(MCIERROR error) {
                const auto code = LOWORD(error);
                return code == MCIERR_INVALID_DEVICE_NAME || code == MCIERR_INVALID_DEVICE_ID;
            }
            static void LogError(const char* operation, MCIERROR error) {
                spdlog::warn("Bath WAV {} failed: MCI={} ownerThread={}", operation, error, ::GetCurrentThreadId());
            }

            void Close(const char* reason) {
                if (!open_) return;
                open_ = false;
                durationMs_ = 0;
                startedAt_ = {};
                statusFailures_ = 0;
                const auto result = Command(L"close TMSIMBathMusic wait");
                if (result == 0 || Missing(result)) {
                    spdlog::debug("Bath WAV closed: reason={} MCI={} ownerThread={}", reason, result, ::GetCurrentThreadId());
                } else {
                    LogError("close", result);
                }
            }

            bool Start() {
                if (!Settings::gVoiceEnabled.load()) return false;
                std::error_code ec;
                const auto path = GameRelativePath(kBathWavRelativePath);
                if (!std::filesystem::is_regular_file(path, ec)) {
                    spdlog::warn("Bath WAV missing or inaccessible (BathMusic.wav)");
                    return false;
                }
                const auto absolute = std::filesystem::absolute(path, ec);
                const auto filename = absolute.wstring();
                if (ec || filename.find(L'"') != std::wstring::npos) {
                    spdlog::warn("Bath WAV invalid path");
                    return false;
                }
                if (open_) {
                    wchar_t mode[64]{};
                    if (Mode(mode) == 0 && _wcsicmp(mode, L"playing") == 0) {
                        spdlog::debug("Bath WAV already playing; preserving current song");
                        return true;
                    }
                    Close("replace inactive session");
                }
                const auto command = L"open \"" + filename + L"\" type waveaudio alias " + kAlias + L" wait";
                auto error = Command(command.c_str());
                if (LOWORD(error) == MCIERR_DUPLICATE_ALIAS || LOWORD(error) == MCIERR_DEVICE_OPEN) {
                    const auto cleanup = Command(L"close TMSIMBathMusic wait");
                    spdlog::warn("Bath WAV stale alias recovery: MCI={}", cleanup);
                    if (cleanup == 0 || Missing(cleanup)) error = Command(command.c_str());
                }
                if (error != 0) { LogError("open", error); return false; }
                open_ = true;
                error = Command(L"set TMSIMBathMusic time format milliseconds wait");
                if (error != 0) { LogError("time format", error); Close("format failed"); return false; }
                wchar_t length[64]{};
                error = mciSendStringW(L"status TMSIMBathMusic length", length, 64, nullptr);
                wchar_t* end = nullptr;
                const auto ms = std::wcstoull(length, &end, 10);
                if (error != 0 || end == length || *end != L'\0' || ms == 0) {
                    if (error) LogError("length", error);
                    else spdlog::warn("Bath WAV invalid duration");
                    Close("length failed");
                    return false;
                }
                durationMs_ = ms;
                error = Command(L"play TMSIMBathMusic from 0");
                if (error != 0) { LogError("play", error); Close("play failed"); return false; }
                startedAt_ = Clock::now();
                for (int attempt = 0; attempt < 6; ++attempt) {
                    PumpMessages();
                    wchar_t mode[64]{};
                    error = Mode(mode);
                    if (error == 0 && _wcsicmp(mode, L"playing") == 0) {
                        spdlog::info("Bath WAV started: duration={}ms ownerThread={} confirmed=true", durationMs_, ::GetCurrentThreadId());
                        return true;
                    }
                    if (Missing(error)) break;
                    if (attempt < 5) std::this_thread::sleep_for(25ms);
                }
                if (error) LogError("startup status", error);
                else spdlog::warn("Bath WAV did not confirm playing during startup");
                Close("startup unconfirmed");
                return false;
            }

            void Poll() {
                if (!open_) return;
                wchar_t mode[64]{};
                const auto result = Mode(mode);
                if (result != 0) {
                    if (Missing(result) || ++statusFailures_ >= 3) {
                        LogError("monitor status", result);
                        Close("status unavailable");
                    }
                    return;
                }
                statusFailures_ = 0;
                if (_wcsicmp(mode, L"playing") == 0) return;
                const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - startedAt_).count();
                if (_wcsicmp(mode, L"stopped") == 0 || elapsed >= static_cast<std::int64_t>(durationMs_) + 5000) {
                    spdlog::debug("Bath WAV ended: elapsed={}ms expected={}ms", elapsed, durationMs_);
                    Close("playback ended");
                }
            }

            std::mutex submitMutex_;
            std::mutex queueMutex_;
            std::condition_variable cv_;
            std::optional<std::packaged_task<bool()>> pending_;
            bool open_{false};
            std::uint64_t durationMs_{0};
            Clock::time_point startedAt_{};
            unsigned statusFailures_{0};
            std::jthread worker_;
        };

        std::mutex gOwnerMutex;
        WavOwner* gOwner = nullptr;
    }

    bool WavFileAvailable() {
        std::error_code ec;
        return std::filesystem::is_regular_file(GameRelativePath(kBathWavRelativePath), ec);
    }

    bool PlayBathWav() {
        try {
            std::scoped_lock lock(gOwnerMutex);
            if (!gOwner) gOwner = new WavOwner();
            return gOwner->Play();
        } catch (const std::exception& e) {
            spdlog::warn("Bath WAV startup exception: {}", e.what());
            return false;
        }
    }

    void StopBathWav() {
        try {
            std::scoped_lock lock(gOwnerMutex);
            if (gOwner) gOwner->Stop();
        } catch (const std::exception& e) {
            spdlog::warn("Bath WAV stop exception: {}", e.what());
        }
    }
}

// mixer output through XAudio2
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <xaudio2.h>
#include <mmreg.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "app/app.h"
#include "audio/audio.h"
#include "core/log.h"

namespace audio {

uint32_t Channels() {
    static const uint32_t n = app::Get().audio_output == 1 ? 6 : 2;
    return n;
}

namespace {

// XAudio2 says the output stopped for good (headphones unplugged, the device switched off or taken by another
// program in exclusive mode): the output is made again on the device that is the default by then
struct Watch : IXAudio2EngineCallback {
    std::atomic<bool> lost{false};
    void STDMETHODCALLTYPE OnProcessingPassStart() override {}
    void STDMETHODCALLTYPE OnProcessingPassEnd() override {}
    void STDMETHODCALLTYPE OnCriticalError(HRESULT) override { lost = true; }
};

struct Output {
    IXAudio2* xa = nullptr;
    IXAudio2MasteringVoice* master = nullptr;
    IXAudio2SourceVoice* voice = nullptr;
    Watch* watch = nullptr;  // one per engine: an abandoned engine keeps its own (it may still call it)
    bool Open() {
        // stereo, or 5.1 with its speaker positions (XAudio2 mixes it down itself where the device has fewer)
        const uint32_t ch = Channels();
        WAVEFORMATEXTENSIBLE wx{};
        WAVEFORMATEX& wf = wx.Format;
        wf.wFormatTag = ch == 2 ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_EXTENSIBLE;
        wf.nChannels = WORD(ch);
        wf.nSamplesPerSec = kRate;
        wf.wBitsPerSample = 32;
        wf.nBlockAlign = WORD(4 * ch);
        wf.nAvgBytesPerSec = kRate * 4 * ch;
        if (ch != 2) {
            wf.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
            wx.Samples.wValidBitsPerSample = 32;
            wx.dwChannelMask = 0x3F;   // KSAUDIO_SPEAKER_5POINT1: FL FR FC LFE BL BR
            // KSDATAFORMAT_SUBTYPE_IEEE_FLOAT, spelled out (ksmedia.h would want its GUIDs linked)
            wx.SubFormat = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
        }
        watch = new Watch;
        if (FAILED(XAudio2Create(&xa, 0, XAUDIO2_DEFAULT_PROCESSOR)) || FAILED(xa->RegisterForCallbacks(watch)) ||
            FAILED(xa->CreateMasteringVoice(&master))) {
            Close();
            return false;
        }
        // (review) 5.1 as the device lays it out: Windows' usual 5.1 has side speakers (0x60F) where the mix says back
        DWORD mask = 0;
        if (ch != 2 && SUCCEEDED(master->GetChannelMask(&mask)) && mask == 0x60F) wx.dwChannelMask = mask;
        if (FAILED(xa->CreateSourceVoice(&voice, &wf))) {
            Close();
            return false;
        }
        if (FAILED(voice->Start())) {   // (to-do 2026-12-03) an output that won't start isn't an open one
            Close();
            return false;
        }
        return true;
    }
    // an output whose engine is stuck inside the sound driver: given up without waiting for it (its DestroyVoice and
    // Release would wait for that thread, perhaps for ever; review), at the cost of what it holds
    void Abandon() {
        voice = nullptr;
        master = nullptr;
        xa = nullptr;
        watch = nullptr;  // left to the abandoned engine
    }
    void Close() {
        if (voice) voice->DestroyVoice();
        if (master) master->DestroyVoice();
        if (xa) {
            xa->UnregisterForCallbacks(watch);
            xa->Release();
        }
        delete watch;
        voice = nullptr;
        master = nullptr;
        xa = nullptr;
        watch = nullptr;
    }
};

}  // namespace

// Release notes of COGBox 0.2.1 and Athelas 1.7.1 (2026-11-14): an output that can't start, or stops, must not stop
// the game's sound clock. Without an output the mixer still runs at the real rate and what it makes goes nowhere (the
// game's sounds and music move on and finish as they would, unheard), and the output is tried again every few seconds.
void StartOutput(std::function<void(float*, uint32_t)> render) {
    std::thread([render] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        constexpr uint32_t kFrames = kRate / 100, kSlots = 4;
        const uint32_t ch = Channels();
        if (ch != 2) LOGR("audio: 5.1 surround ([audio] output)");
        std::vector<float> bufs(kSlots * kFrames * ch);
        Output out;
        bool open = out.Open();
        auto fill = [&](float* b) {
            // paused (app::Held): the mixer takes no time, so the game's sounds and music wait where they were;
            // muted, they play on unheard
            if (app::Held()) std::fill(b, b + kFrames * ch, 0.0f);
            else {
                render(b, kFrames);
                if (app::Muted()) std::fill(b, b + kFrames * ch, 0.0f);
            }
        };
        using clock = std::chrono::steady_clock;
        auto next = clock::now();               // without an output: when the next 10 ms are due
        auto retry = clock::now() + std::chrono::seconds(3);
        auto last_taken = clock::now();         // with one: when it last took a buffer
        uint32_t queued_was = 0;
        bool stuck = false;                      // it took nothing for two seconds (else: the device went away)
        int failures = 0;                        // reopenings since sound last played: the wait grows, the log says once
        if (!open) {
            LOGE("audio: no sound output (XAudio2 couldn't start one); the game runs silent and tries again");
            failures = 1;
        }
        for (uint32_t n = 0;;) {
            if (open && (out.watch->lost || stuck)) {
                if (failures == 0)
                    LOGR("audio: the sound output %s; the game runs silent and tries the default device again",
                         stuck ? "took nothing for two seconds" : "stopped (device unplugged or changed)");
                if (stuck) out.Abandon();
                else out.Close();
                stuck = false;
                open = false;
                next = clock::now();
                retry = clock::now() + std::chrono::milliseconds(failures == 0 ? 500 : std::min(30000, 3000 << std::min(failures, 3)));
                failures++;
            }
            if (!open) {
                if (clock::now() >= retry) {
                    if ((open = out.Open())) {
                        last_taken = clock::now();
                        queued_was = 0;
                        continue;
                    }
                    retry = clock::now() + std::chrono::seconds(std::min(30, 3 << std::min(failures, 3)));
                    failures++;
                }
                // the real rate, unheard
                auto now = clock::now();
                if (now < next) {
                    Sleep(2);
                    continue;
                }
                if (now - next > std::chrono::milliseconds(200)) next = now;  // after a stall: no burst to catch up
                next += std::chrono::milliseconds(10);
                fill(&bufs[(n % kSlots) * kFrames * ch]);
                n++;
                continue;
            }
            XAUDIO2_VOICE_STATE st;
            out.voice->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (st.BuffersQueued < queued_was) {
                last_taken = clock::now();
                if (failures) LOGR("audio: sound output back");
                failures = 0;
            }
            queued_was = st.BuffersQueued;
            if (st.BuffersQueued >= 3) {
                // an output that takes nothing for two seconds without saying it failed: made again the same way
                if (clock::now() - last_taken > std::chrono::seconds(2)) stuck = true;
                Sleep(2);
                continue;
            }
            float* b = &bufs[(n % kSlots) * kFrames * ch];
            fill(b);
            XAUDIO2_BUFFER xb{};
            xb.AudioBytes = kFrames * 4 * ch;
            xb.pAudioData = reinterpret_cast<const BYTE*>(b);
            // (to-do 2026-12-03) a buffer the output refused takes no slot: the output is closed and made again, with
            // the usual growing wait (as for a device that went away)
            if (const HRESULT hs = out.voice->SubmitSourceBuffer(&xb); FAILED(hs)) {
                static int told = 0;
                if (told++ < 3) LOGW("audio: the sound output refused a buffer (%08lX): opening it again", static_cast<unsigned long>(hs));
                out.watch->lost = true;
                Sleep(2);
                continue;
            }
            queued_was = st.BuffersQueued + 1;
            n++;  // only a submitted buffer takes a slot, XAudio2 still reads the queued ones
        }
    }).detach();
}

}  // namespace audio

// mixer output through SDL (Linux: PipeWire, PulseAudio or ALSA, whichever SDL finds); what audio/xaudio2.cpp is on
// Windows
#ifndef _WIN32
#include <SDL3/SDL.h>

#include <algorithm>
#include <vector>

#include "app/app.h"
#include "audio/audio.h"
#include "core/log.h"

namespace audio {

namespace {
constexpr uint32_t kFrames = kRate / 100;   // the mixer is asked for 10 ms at a time, as on Windows
std::function<void(float*, uint32_t)> g_render;
std::vector<float> g_block;

bool Start() {
    static const bool ok = [] {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO)) return true;
        LOGE("audio: SDL could not start its sound side, no sound: %s", SDL_GetError());
        return false;
    }();
    return ok;
}

// SDL's own thread: the stream wants more
void Feed(void*, SDL_AudioStream* stream, int additional, int) {
    const uint32_t ch = Channels();
    const int block = int(kFrames * ch * sizeof(float));
    while (additional > 0) {
        float* b = g_block.data();
        // paused (app::Held): the mixer takes no time, so the game's sounds and music wait where they were; muted,
        // they play on unheard
        if (app::Held()) std::fill(b, b + kFrames * ch, 0.0f);
        else {
            g_render(b, kFrames);
            if (app::Muted()) std::fill(b, b + kFrames * ch, 0.0f);
        }
        SDL_PutAudioStreamData(stream, b, block);
        additional -= block;
    }
}
}  // namespace

uint32_t Channels() {
    static const uint32_t n = [] {
        uint32_t want = app::Get().speakers;  // 0 auto, 1 stereo, 2 5.1
        if (want == 1) {
            LOGR("audio: stereo (the Speakers setting)");
            return 2u;
        }
        if (want == 2) {
            LOGR("audio: 5.1 surround (the Speakers setting)");
            return 6u;
        }
        SDL_AudioSpec spec{};
        int frames = 0;
        bool known = Start() && SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &frames);
        bool surround = known && spec.channels >= 6;
        LOGR("audio: the sound device has %d channels: %s (Speakers: auto)", known ? spec.channels : 0, surround ? "5.1 surround" : "stereo");
        return surround ? 6u : 2u;
    }();
    return n;
}

void StartOutput(std::function<void(float*, uint32_t)> render) {
    const uint32_t ch = Channels();
    if (!Start()) return;
    g_render = std::move(render);
    g_block.assign(kFrames * ch, 0.0f);
    // 5.1 in SDL's order is the Xbox's: front left, front right, centre, sub, rear left, rear right
    SDL_AudioSpec spec{SDL_AUDIO_F32, int(ch), int(kRate)};
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "480");
    SDL_AudioStream* stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, Feed, nullptr);
    if (!stream) {
        LOGE("audio: no sound device could be opened, no sound: %s", SDL_GetError());
        return;
    }
    SDL_ResumeAudioStreamDevice(stream);
    SDL_AudioSpec dev{};
    SDL_GetAudioStreamFormat(stream, nullptr, &dev);
    LOGR("audio: output %u channels (SDL, %s; the device takes %d channels at %d Hz)", ch,
         SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?", dev.channels, dev.freq);
}

}  // namespace audio
#endif  // !_WIN32

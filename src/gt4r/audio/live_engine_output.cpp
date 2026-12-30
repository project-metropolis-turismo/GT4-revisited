#include "gt4r/audio/live_engine_output.h"

#include "audio/voice_mixer.h"
#include "base/log.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

namespace gt4r::audio {

namespace {

// A bank's voice at the center of the game's panner (120 of 127), through the mix's output trim.
constexpr float kVoiceGain = gt3r::VoiceMixer::kOutputTrim * 120.0f / 127.0f;

} // namespace

LiveEngineOutput::LiveEngineOutput(std::shared_ptr<LiveEngine> engine, LiveEngineHost host) : engine_(std::move(engine)), host_(std::move(host)) {
    if (host_.tap) {
        host_.tap->outputs_.push_back(this);
        follow();
    } else open();
}

LiveEngineOutput::~LiveEngineOutput() {
    if (host_.tap) std::erase(host_.tap->outputs_, this);
    close();
}

void LiveEngineTap::add(s16* out, size_t frames) {
    if (frames == 0) return;
    buffer_.resize(frames * 2);
    for (LiveEngineOutput* o : outputs_) {
        o->engine_->render(buffer_.data(), int(frames));
        const float gain = 32768.0f * o->volume_ * kVoiceGain;
        for (size_t i = 0; i < frames * 2; ++i) out[i] = s16(std::clamp(std::lround(float(out[i]) + buffer_[i] * gain), -32768L, 32767L));
    }
}

void SDLCALL LiveEngineOutput::feed(void* user, SDL_AudioStream* stream, int additional, int) {
    auto* self = static_cast<LiveEngineOutput*>(user);
    const int frames = additional / int(2 * sizeof(float));
    if (frames <= 0) return;
    if (self->buffer_.size() < size_t(frames) * 2) self->buffer_.resize(size_t(frames) * 2);
    self->engine_->render(self->buffer_.data(), frames);
    SDL_PutAudioStreamData(stream, self->buffer_.data(), frames * int(2 * sizeof(float)));
}

void LiveEngineOutput::open() {
    device_ = host_.device ? host_.device() : SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, LiveEngine::kRate};
    stream_ = SDL_OpenAudioDeviceStream(device_, &spec, feed, this);
    if (!stream_) {
        LOG_WARN("Live engine sound: no stream: %s", SDL_GetError());
        wait_ = 120;
        return;
    }
    volume_ = -1;
    follow();
    SDL_ResumeAudioStreamDevice(stream_);
}

void LiveEngineOutput::close() {
    if (stream_) SDL_DestroyAudioStream(stream_);
    stream_ = nullptr;
}

void LiveEngineOutput::follow() {
    const float volume = host_.effects_volume ? std::clamp(host_.effects_volume(), 0.0f, 1.0f) : 1.0f;
    if (host_.tap) {
        volume_ = volume;
        return;
    }
    if (!stream_) {
        if (--wait_ <= 0) open();
        return;
    }
    if (host_.device && host_.device() != device_) {
        close();
        open();
        if (!stream_) return;
    }
    if (volume != volume_) {
        volume_ = volume;
        SDL_SetAudioStreamGain(stream_, volume * kVoiceGain);
    }
}

} // namespace gt4r::audio

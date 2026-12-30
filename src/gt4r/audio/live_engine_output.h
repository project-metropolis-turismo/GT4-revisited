#pragma once

// A live engine sound's way to the loudspeaker: a stream of its own on the playback device the game's sound is on,
// filled from the audio thread (live_engine.h), at the level a bank's voice has in the game's mix. A recorded run
// (video/video_recorder.h) opens no device: the recorder takes the sound a frame at a time instead (LiveEngineTap).

#include "gt4r/audio/live_engine.h"
#include "gt4r/base/types.h"

#include <SDL3/SDL_audio.h>

#include <functional>
#include <memory>
#include <vector>

namespace gt4r::audio {

// What the stream follows: the playback device the game's sound is on (gt3r::AudioEngine::output_device_id), the Sound
// effects volume setting, 0..1, and whether the game's sound is being captured for a video instead of played
// (gt3r::AudioEngine::capturing), which this stream is no part of.
class LiveEngineOutput;

// A recorded run's live engine sounds: every output given this tap opens no device and is added here instead, so the
// sound keeps step with the frames however slowly they are drawn. Used on the game's thread alone.
class LiveEngineTap {
public:
    // Adds the next `frames` stereo frames of every output to `out` (s16, at LiveEngine::kRate).
    void add(s16* out, size_t frames);

private:
    friend class LiveEngineOutput;
    std::vector<LiveEngineOutput*> outputs_;
    std::vector<float> buffer_;
};

struct LiveEngineHost {
    std::function<u32()> device;
    std::function<float()> effects_volume;
    std::function<bool()> capturing;
    std::shared_ptr<LiveEngineTap> tap; // a recorded run's (null: the sound plays on the device)
    explicit operator bool() const { return bool(device); }
};

class LiveEngineOutput {
public:
    LiveEngineOutput(std::shared_ptr<LiveEngine> engine, LiveEngineHost host);
    ~LiveEngineOutput();
    LiveEngineOutput(const LiveEngineOutput&) = delete;
    LiveEngineOutput& operator=(const LiveEngineOutput&) = delete;

    bool ok() const { return stream_ != nullptr || host_.tap; } // the stream is open, or a recorder takes the sound
    // One step of the game: the stream moves with the game's sound to another device, and takes the volume setting.
    void follow();

private:
    friend class LiveEngineTap;
    void open();
    void close();
    static void SDLCALL feed(void* user, SDL_AudioStream* stream, int additional, int total);

    std::shared_ptr<LiveEngine> engine_;
    LiveEngineHost host_;
    SDL_AudioStream* stream_ = nullptr;
    u32 device_ = 0;
    float volume_ = -1;
    int wait_ = 0; // steps until the next try at opening the stream
    std::vector<float> buffer_; // the audio thread's
};

} // namespace gt4r::audio

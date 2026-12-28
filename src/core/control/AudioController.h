/*
 * Xournal++
 *
 * Audio Recording / Playing controller
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include "config-features.h"  // for ENABLE_AUDIO
#ifdef ENABLE_AUDIO

#include <cstddef>  // for size_t
#include <memory>   // for make_unique, unique_ptr
#include <vector>   // for vector

#include "filesystem.h"  // for path

class Control;
class DeviceInfo;
class Settings;

class AudioController final {
public:
    // Todo convert Pointers to reference (changes to control.cpp are necessary)
    AudioController(Settings* settings, Control* control);
    ~AudioController();

    bool startRecording();
    bool stopRecording();
    bool isRecording() const;

    bool isPlaying() const;
    bool startPlayback(fs::path const& file, unsigned int timestamp);
    void pausePlayback();
    void continuePlayback();
    void stopPlayback();
    void seekForwards();
    void seekBackwards();

    fs::path const& getAudioFilename() const;
    fs::path getAudioFolder() const;
    size_t getStartTime() const;
    std::vector<DeviceInfo> getOutputDevices();
    std::vector<DeviceInfo> getInputDevices();

private:
    Settings& settings;
    Control& control;

    struct Backend;

    /**
     * The recorder and the player. They are created when they are needed for the first time, because PortAudio then
     * asks every sound device of the computer for its capabilities, which takes a noticeable part of a second.
     *
     * @return nullptr if PortAudio cannot be used
     */
    Backend* getBackend();

    std::unique_ptr<Backend> backend;

    fs::path audioFilename;
    size_t timestamp = 0;
};
#else
class AudioController final {};
#endif

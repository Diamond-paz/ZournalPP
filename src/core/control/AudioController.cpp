#include "AudioController.h"

#include <array>      // for array
#include <cstdio>     // for snprintf
#include <ctime>      // for tm, localtime, time
#include <exception>  // for exception
#include <string>     // for string, allocator

#include <glib.h>                         // for g_get_monotonic_time, g_warning
#include <portaudiocpp/PortAudioCpp.hxx>  // for AutoSystem

#include "audio/AudioPlayer.h"                   // for AudioPlayer
#include "audio/AudioRecorder.h"                 // for AudioRecorder
#include "audio/DeviceInfo.h"                    // for DeviceInfo
#include "control/Control.h"                     // for Control
#include "control/actions/ActionDatabase.h"      // for ActionDatabase
#include "control/settings/Settings.h"           // for Settings
#include "gui/MainWindow.h"                      // for MainWindow
#include "gui/toolbarMenubar/ToolMenuHandler.h"  // for ToolMenuHandler
#include "util/XojMsgBox.h"                      // for XojMsgBox
#include "util/i18n.h"                           // for _
#include "util/safe_casts.h"                     // for as_signed

using std::string;
using std::vector;

struct AudioController::Backend {
    Backend(Control& control, Settings& settings): recorder(settings), player(control, settings) {}

    /**
     * RAII initializer don't move below the portaudio::System::instance() calls in
     * AudioRecorder and AudioPlayer
     * */
    portaudio::AutoSystem autoSys;
    AudioRecorder recorder;
    AudioPlayer player;
};

AudioController::AudioController(Settings* settings, Control* control):
        settings(*settings), control(*control) {}

AudioController::~AudioController() = default;

auto AudioController::getBackend() -> Backend* {
    if (!this->backend) {
        try {
            this->backend = std::make_unique<Backend>(this->control, this->settings);
        } catch (const std::exception& e) {
            g_warning("Audio is not available: %s", e.what());
        }
    }
    return this->backend.get();
}

auto AudioController::startRecording() -> bool {
    if (!this->isRecording()) {
        if (getAudioFolder().empty()) {
            return false;
        }
        auto* audio = getBackend();
        if (!audio) {
            return false;
        }

        this->timestamp = static_cast<size_t>(g_get_monotonic_time() / 1000);

        std::array<char, 50> buffer{};
        time_t secs = time(nullptr);
        tm* t = localtime(&secs);
        // This prints the date and time in ISO format.
        snprintf(buffer.data(), buffer.size(), "%04d-%02d-%02d_%02d-%02d-%02d", t->tm_year + 1900, t->tm_mon + 1,
                 t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec);
        string data(buffer.data());
        data += ".ogg";

        audioFilename = data;

        g_message("Start recording");

        bool isRecording = audio->recorder.start(getAudioFolder() / data);

        if (!isRecording) {
            audioFilename = "";
            this->timestamp = 0;
        }

        return isRecording;
    }
    return false;
}

auto AudioController::stopRecording() -> bool {
    if (isRecording()) {
        audioFilename = "";
        this->timestamp = 0;

        g_message("Stop recording");

        this->backend->recorder.stop();
    }
    return true;
}

auto AudioController::isRecording() const -> bool { return this->backend && this->backend->recorder.isRecording(); }

auto AudioController::isPlaying() const -> bool { return this->backend && this->backend->player.isPlaying(); }

auto AudioController::startPlayback(fs::path const& file, unsigned int timestamp) -> bool {
    auto* audio = getBackend();
    if (!audio) {
        return false;
    }
    audio->player.stop();
    bool status = audio->player.start(file, timestamp);
    if (status) {
        auto* actionDB = this->control.getActionDatabase();
        actionDB->enableAction(Action::AUDIO_PAUSE_PLAYBACK, true);
        actionDB->enableAction(Action::AUDIO_STOP_PLAYBACK, true);
        actionDB->enableAction(Action::AUDIO_SEEK_FORWARDS, true);
        actionDB->enableAction(Action::AUDIO_SEEK_BACKWARDS, true);
    }
    return status;
}

void AudioController::pausePlayback() {
    this->control.getActionDatabase()->setActionState(Action::AUDIO_PAUSE_PLAYBACK, true);

    if (this->backend) {
        this->backend->player.pause();
    }
}

void AudioController::seekForwards() {
    if (this->backend) {
        this->backend->player.seek(as_signed(this->settings.getDefaultSeekTime()));
    }
}

void AudioController::seekBackwards() {
    if (this->backend) {
        this->backend->player.seek(-1 * as_signed(this->settings.getDefaultSeekTime()));
    }
}

void AudioController::continuePlayback() {
    this->control.getActionDatabase()->setActionState(Action::AUDIO_PAUSE_PLAYBACK, false);

    if (this->backend) {
        this->backend->player.play();
    }
}

void AudioController::stopPlayback() {
    if (this->backend) {
        this->backend->player.stop();
    }
}

auto AudioController::getAudioFilename() const -> fs::path const& { return this->audioFilename; }

auto AudioController::getAudioFolder() const -> fs::path {
    auto const& af = this->settings.getAudioFolder();

    if (!fs::is_directory(af)) {
        string msg = _("Audio folder not set or invalid! Recording won't work!\nPlease set the "
                       "recording folder under \"Preferences > Audio recording\"");
        XojMsgBox::showErrorToUser(this->control.getGtkWindow(), msg);
        return fs::path{};
    }
    return af;
}

auto AudioController::getStartTime() const -> size_t { return this->timestamp; }

auto AudioController::getOutputDevices() -> vector<DeviceInfo> {
    auto* audio = getBackend();
    return audio ? audio->player.getOutputDevices() : vector<DeviceInfo>();
}

auto AudioController::getInputDevices() -> vector<DeviceInfo> {
    auto* audio = getBackend();
    return audio ? audio->recorder.getInputDevices() : vector<DeviceInfo>();
}

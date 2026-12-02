#pragma once

// Hardware interfaces. The core talks only to these; each target
// (platform/esp32, platform/desktop) provides an implementation.
// Plain C++17, no Arduino or SDL headers.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace radio {

constexpr uint32_t kSampleRate = 44100;

// Mono 16-bit PCM output. Must never block.
class AudioOut {
public:
    virtual ~AudioOut() = default;
    virtual bool begin(uint32_t sampleRate) = 0;
    // Frames that can be written right now without blocking.
    virtual size_t availableFrames() = 0;
    // Returns the number of frames accepted.
    virtual size_t write(const int16_t* samples, size_t frames) = 0;
};

// Encoder input accumulated since the previous read(), plus the volume knob.
struct InputState {
    int dialSteps = 0;     // + clockwise, - counter-clockwise
    bool pressed = false;  // button was pressed at least once
    bool held = false;     // button is down right now (debounced)
    float knob = -1;       // volume knob position 0..1; -1 = no new reading
};

class Input {
public:
    virtual ~Input() = default;
    virtual bool begin() = 0;
    virtual InputState read() = 0;
};

// What the radio wants on screen. How it looks is up to each screen (src/ui).
struct DisplayState {
    int dial = 0;  // dial position and range, tenths of MHz
    int dialMin = 0;
    int dialMax = 0;
    char station[32] = "";  // name of the station in range, empty if none
    float signal = 0;       // 0..1
    int hour = 0;           // local time
    int minute = 0;
    float volume = -1;      // knob level 0..1, -1 before the first reading
    bool flash = false;     // encoder button feedback
    // Screen brightness 0..1 (night dimming, the sleep timer). 0 = dark.
    float brightness = 1;

    // The hidden menu (hold the encoder button). While `menu` (its title) is
    // set, screens show the menu instead of the dial.
    static constexpr int kMenuRows = 12;
    struct MenuRow {
        char label[28] = "";
        char value[16] = "";  // shown on the right, may be empty
    };
    char menu[24] = "";
    MenuRow rows[kMenuRows];
    int rowCount = 0;
    int selected = 0;      // highlighted row
    bool editing = false;  // the highlighted row's value is being changed
    char hint[32] = "";    // one short line under the rows
    // A page of text instead of choices: the rows are lines (labels only),
    // already scrolled, with nothing highlighted.
    bool text = false;
    bool moreAbove = false;  // text: lines scrolled off above / below
    bool moreBelow = false;
};

class Display {
public:
    virtual ~Display() = default;
    virtual bool begin() = 0;
    virtual void show(const DisplayState& state) = 0;
    // Mono audio as it's rendered, before the volume knob, for a screen that
    // draws it. Called from the audio path, so it must never block.
    virtual void audio(const int16_t* samples, size_t count) {
        (void)samples;
        (void)count;
    }
};

class Clock {
public:
    virtual ~Clock() = default;
    virtual bool begin() = 0;
    // Recipient's local wall-clock time as seconds since 1970-01-01 00:00,
    // with no timezone applied (what the DS3231 stores).
    virtual int64_t now() = 0;
    // Monotonic milliseconds for UI timing. Unaffected by clock changes.
    virtual uint32_t millis() = 0;
    // Sets the time (same units as now()). False if it can't be kept, e.g.
    // no RTC: then it only lasts until power-off, if at all.
    virtual bool set(int64_t localSeconds) {
        (void)localSeconds;
        return false;
    }
};

class File {
public:
    virtual ~File() = default;
    virtual size_t read(uint8_t* dst, size_t len) = 0;
    virtual bool seek(uint32_t pos) = 0;
    virtual uint32_t position() = 0;
    virtual uint32_t size() = 0;
};

// Paths are absolute from the content root, e.g. "/system/config.json".
class Storage {
public:
    virtual ~Storage() = default;
    virtual bool begin() = 0;
    virtual bool exists(const char* path) = 0;
    // Returns nullptr if the file can't be opened.
    virtual std::unique_ptr<File> open(const char* path) = 0;
    // Names (not paths) of the entries in a folder, unsorted, skipping
    // hidden ones. Returns false if the folder can't be read.
    virtual bool list(const char* dir, std::vector<std::string>& names) = 0;
    // After read errors: try to bring the storage back (e.g. remount the SD
    // card). All open Files must be closed first. Returns true if it is
    // usable again. May take a while; called rarely.
    virtual bool recover() { return false; }
};

// Small things to remember across power cycles. Kept off the content storage:
// the SD card is never written to.
class Settings {
public:
    virtual ~Settings() = default;
    // Last saved dial position, tenths of MHz. False if nothing was saved yet.
    virtual bool loadDial(int& dial) = 0;
    // May stall everything for some milliseconds (a flash write), so call rarely.
    virtual void saveDial(int dial) = 0;
    // Other small numbers, by key (at most 15 characters). Same cost as saveDial.
    virtual bool loadInt(const char* key, int& value) {
        (void)key;
        (void)value;
        return false;
    }
    virtual void saveInt(const char* key, int value) {
        (void)key;
        (void)value;
    }
};

// The device itself, for the hidden menu's info page and USB drive entry.
class System {
public:
    virtual ~System() = default;
    struct Info {
        uint64_t cardBytes = 0;  // 0 = unknown
        uint64_t freeBytes = 0;
        bool hasFree = false;
        bool clockChip = false;  // a real-time clock answered
        char build[16] = "";     // firmware build date, e.g. "Dec 2 2026"
        // From the compiler's __DATE__ ("Dec  2 2026").
        void setBuild(const char* date) {
            size_t n = 0;
            for (const char* c = date; *c && n + 1 < sizeof(build); ++c)
                if (*c != ' ' || (n > 0 && build[n - 1] != ' ')) build[n++] = *c;
            build[n] = 0;
        }
    };
    // May read the card (free space): call only on request, not every update.
    virtual Info info() { return {}; }
    // Restarts the radio as a USB drive (see UsbDrive.h). Doesn't return if it
    // can; false where there's no such mode (the simulator).
    virtual bool startUsbDrive() { return false; }
};

struct Platform {
    AudioOut& audio;
    Input& input;
    Display& display;
    Clock& clock;
    Storage& storage;
    Settings& settings;
    System& system;
};

}  // namespace radio

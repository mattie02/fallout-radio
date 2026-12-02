#include "platform/esp32/UsbDrive.h"

#include <Arduino.h>
#include <SD.h>
#include <USB.h>
#include <USBMSC.h>

#include <atomic>
#include <cstring>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "diskio.h"
#include "esp_system.h"
#include "ff.h"
#include "soc/rtc_cntl_reg.h"

#include "core/CivilTime.h"
#include "platform/esp32/Esp32Platform.h"
#include "platform/esp32/Esp32Tft.h"
#include "platform/esp32/Pins.h"

// The SD library's sector I/O, which can move several sectors per card
// command. (SD.readRAW/writeRAW do one 512-byte sector per command, which at
// 4 MHz is too slow for macOS: it gives up mounting after 20 s while still
// reading the FAT.) Not in the library's header, but not static either.
DRESULT ff_sd_read(uint8_t pdrv, uint8_t* buffer, DWORD sector, UINT count);
DRESULT ff_sd_write(uint8_t pdrv, const uint8_t* buffer, DWORD sector, UINT count);

namespace radio {

namespace {

constexpr uint32_t kSector = 512;  // SD cards over SPI always use 512-byte sectors

// The library keeps the card's drive number to itself.
struct SdDrive : fs::SDFS {
    static uint8_t number() { return SD.*(&SdDrive::_pdrv); }
};

// Drive mode only: faster card clocks to try, fastest first. Each must read
// back the same data as the playback clock (pins::kSdSpiHz) before it's used;
// 20 MHz has failed during playback on this wiring.
constexpr uint32_t kTryHz[] = {16000000, 10000000, 8000000};
constexpr uint32_t kCheckSectors = 512;  // 256 KB from the start of the card

// What the last drive session did, kept across the restart that ends it (but
// not a power-off) so `usbdrive` can report it over the serial port.
struct DriveLog {
    static constexpr uint32_t kMagic = 0x55534244;  // "USBD"
    uint32_t magic;
    uint32_t clockMhz;     // card clock the session ended on
    uint32_t startMhz;     // card clock the speed check picked
    uint32_t readKB;
    uint32_t writtenKB;
    uint32_t readErrors;   // card reads that failed
    uint32_t writeErrors;  // card writes that failed
    uint32_t verifyFails;  // writes that read back different
    uint32_t recoveries;   // card remounted after an error
    uint32_t hostErrors;   // errors passed on to the computer
    uint32_t ejected;
};
RTC_NOINIT_ATTR DriveLog lastDrive;
// Set by restartAsUsbDrive(); survives the software restart, not a power-off.
constexpr uint32_t kDriveOnRestart = 0x55534244;  // "USBD"
RTC_NOINIT_ATTR uint32_t driveOnRestart;
DriveLog& logged = lastDrive;

USBMSC msc;
uint8_t drive = 0xFF;
Esp32Storage* card = nullptr;
uint32_t clockHz = 0;

// Set by TinyUSB's task, read by the loop below.
std::atomic<bool> ejected{false};
std::atomic<uint32_t> bytesRead{0};
std::atomic<uint32_t> bytesWritten{0};

// Recovery: after a failed transfer the SD library marks the card not ready
// and refuses everything until it's mounted again. Mounting needs more stack
// than TinyUSB's 4 KB task has, so its callbacks ask the loop to do it, and
// wait.
SemaphoreHandle_t recoverAsk = nullptr;
SemaphoreHandle_t recoverDone = nullptr;
std::atomic<bool> recoverOk{false};

bool recover() {
    xSemaphoreGive(recoverAsk);
    xSemaphoreTake(recoverDone, portMAX_DELAY);
    return recoverOk;
}

// Runs on the loop: remount at the playback clock, which is proven, and stay there.
void serveRecovery() {
    if (xSemaphoreTake(recoverAsk, 0) != pdTRUE) return;
    ++logged.recoveries;
    Serial.printf("usb drive: card error at %u MHz; remounting at %u MHz\n", clockHz / 1000000,
                  pins::kSdSpiHz / 1000000);
    recoverOk = card->remountAt(pins::kSdSpiHz);
    drive = SdDrive::number();
    clockHz = pins::kSdSpiHz;
    logged.clockMhz = clockHz / 1000000;
    xSemaphoreGive(recoverDone);
}

bool readSectors(uint32_t lba, uint8_t* buf, uint32_t count) {
    if (ff_sd_read(drive, buf, lba, count) == RES_OK) return true;
    ++logged.readErrors;
    return false;
}

// Writes, then reads back and compares, so a write that went wrong is caught
// here rather than found later as a broken song.
bool writeVerified(uint32_t lba, const uint8_t* buf, uint32_t count) {
    if (ff_sd_write(drive, buf, lba, count) != RES_OK) {
        ++logged.writeErrors;
        return false;
    }
    static uint8_t check[8 * kSector];
    constexpr uint32_t kChunk = sizeof(check) / kSector;
    for (uint32_t i = 0; i < count; i += kChunk) {
        const uint32_t n = count - i < kChunk ? count - i : kChunk;
        if (!readSectors(lba + i, check, n)) return false;
        if (std::memcmp(check, buf + i * kSector, n * kSector) != 0) {
            ++logged.verifyFails;
            return false;
        }
    }
    return true;
}

// The host moves whole sectors, up to 4 KB per call; `offset` is always 0 then.
// On an error: remount the card at the playback clock and try once more; if
// that fails too, the computer gets the error (and says the copy failed).
int32_t onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t size) {
    if (offset || size % kSector) return -1;
    auto* buf = static_cast<uint8_t*>(buffer);
    if (!readSectors(lba, buf, size / kSector) && !(recover() && readSectors(lba, buf, size / kSector))) {
        ++logged.hostErrors;
        return -1;
    }
    bytesRead += size;
    logged.readKB = bytesRead >> 10;
    return static_cast<int32_t>(size);
}

int32_t onWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t size) {
    if (offset || size % kSector) return -1;
    if (!writeVerified(lba, buffer, size / kSector) && !(recover() && writeVerified(lba, buffer, size / kSector))) {
        ++logged.hostErrors;
        return -1;
    }
    bytesWritten += size;
    logged.writtenKB = bytesWritten >> 10;
    return static_cast<int32_t>(size);
}

// FNV-1a over the first kCheckSectors sectors, 4 KB at a time. Sets `ok` false
// on a read error. `us` gets the time taken.
uint32_t checksum(bool& ok, uint32_t& us) {
    static uint8_t buf[8 * kSector];
    constexpr uint32_t kChunk = sizeof(buf) / kSector;
    uint32_t h = 2166136261u;
    ok = true;
    const uint32_t start = micros();
    for (uint32_t s = 0; s < kCheckSectors; s += kChunk) {
        if (ff_sd_read(drive, buf, s, kChunk) != RES_OK) {
            ok = false;
            break;
        }
        for (uint8_t b : buf) h = (h ^ b) * 16777619u;
    }
    us = micros() - start;
    return h;
}

void printRate(const char* what, uint32_t hz, uint32_t us) {
    Serial.printf("  %s at %u MHz: %.2f MB/s\n", what, hz / 1000000,
                  us ? kCheckSectors * kSector / static_cast<double>(us) : 0.0);
}

// Use the fastest clock that reads the same data as the playback clock, twice.
uint32_t pickClock(Esp32Storage& card) {
    bool ok;
    uint32_t us;
    const uint32_t expect = checksum(ok, us);
    if (!ok) return pins::kSdSpiHz;
    printRate("read", pins::kSdSpiHz, us);
    for (uint32_t hz : kTryHz) {
        if (!card.remountAt(hz)) {
            Serial.printf("  %u MHz: card didn't start\n", hz / 1000000);
            continue;
        }
        drive = SdDrive::number();
        bool ok1, ok2;
        const bool same = checksum(ok1, us) == expect && ok1 && checksum(ok2, us) == expect && ok2;
        if (same) {
            printRate("read", hz, us);
            return hz;
        }
        Serial.printf("  %u MHz: read errors or different data\n", hz / 1000000);
    }
    card.remountAt(pins::kSdSpiHz);
    drive = SdDrive::number();
    return pins::kSdSpiHz;
}

// Eject in Finder sends "stop, unload". Writes are already on the card by then
// (each one finishes before its callback returns).
bool onStartStop(uint8_t, bool start, bool loadEject) {
    if (loadEject && !start) ejected = true;
    return true;
}

void show(Esp32Tft& screen, Esp32Clock& clock, const char* text, bool busy) {
    DisplayState s;
    s.dialMin = 880;
    s.dialMax = 1080;
    s.dial = s.dialMin;
    std::strncpy(s.station, text, sizeof(s.station) - 1);
    s.signal = 1;
    const CivilTime t = fromSeconds(clock.now());
    s.hour = t.hour;
    s.minute = t.minute;
    s.flash = busy;  // blinks while the computer is reading or writing
    screen.show(s);
}

}  // namespace

void reportUsbDrive(Print& out) {
    const DriveLog& d = lastDrive;
    if (d.magic != DriveLog::kMagic) {
        out.println("usb drive: no session since power-on");
        return;
    }
    out.printf("usb drive: last session %s; card clock %u MHz (picked %u)\n",
               d.ejected ? "ended by eject" : "ended without eject", d.clockMhz, d.startMhz);
    out.printf("  read %u KB, wrote %u KB\n", d.readKB, d.writtenKB);
    out.printf("  card read errors %u, write errors %u, verify failures %u, recoveries %u, errors to computer %u\n",
               d.readErrors, d.writeErrors, d.verifyFails, d.recoveries, d.hostErrors);
}

void restartAsUsbDrive() {
    driveOnRestart = kDriveOnRestart;
    esp_restart();
}

bool usbDriveRequested() {
    if (driveOnRestart == kDriveOnRestart) {
        driveOnRestart = 0;
        return true;
    }
    pinMode(pins::kEncoderSw, INPUT_PULLUP);
    delay(20);  // let the pull-up settle
    for (int i = 0; i < 5; ++i) {
        if (digitalRead(pins::kEncoderSw) != LOW) return false;
        delay(10);
    }
    return true;
}

void runUsbDrive(Esp32Tft& screen) {
    Serial.println("\nUSB drive mode: the SD card is on the native USB port. Eject it to restart.");
    screen.begin();
    Esp32Clock clock;
    clock.begin();

    Esp32Storage cardStorage;
    if (!cardStorage.begin()) {
        Serial.println("USB drive mode: no SD card. Switch off, check the card, try again.");
        for (;;) {
            show(screen, clock, "NO SD CARD", false);
            delay(1000);
        }
    }
    drive = SdDrive::number();
    show(screen, clock, "USB DRIVE", true);
    Serial.println("testing card speeds:");
    const uint32_t hz = pickClock(cardStorage);
    if (!SD.numSectors()) {
        Serial.println("USB drive mode: lost the card. Switch off and try again.");
        for (;;) {
            show(screen, clock, "NO SD CARD", false);
            delay(1000);
        }
    }
    Serial.printf("card clock: %u MHz\n", hz / 1000000);
    clockHz = hz;
    card = &cardStorage;
    std::memset(&logged, 0, sizeof(logged));
    logged.magic = DriveLog::kMagic;
    logged.startMhz = logged.clockMhz = hz / 1000000;
    recoverAsk = xSemaphoreCreateBinary();
    recoverDone = xSemaphoreCreateBinary();
    const uint32_t sectors = SD.numSectors();
    Serial.printf("card: %u sectors of %u bytes (%u MB)\n", sectors, SD.sectorSize(),
                  static_cast<unsigned>(static_cast<uint64_t>(sectors) * SD.sectorSize() >> 20));

    msc.vendorID("Radio");      // up to 8 characters
    msc.productID("SD Card");   // up to 16
    msc.productRevision("1.0");  // up to 4
    msc.onRead(onRead);
    msc.onWrite(onWrite);
    msc.onStartStop(onStartStop);
    msc.mediaPresent(true);
    msc.isWritable(true);
    msc.begin(sectors, SD.sectorSize());
    USB.productName("Vintage Radio");
    USB.begin();  // takes the native port from USB Serial/JTAG until restart

    uint32_t lastBytes = 0;
    uint32_t lastReportMs = 0;
    char label[32];
    while (!ejected) {
        serveRecovery();
        const uint32_t bytes = bytesRead + bytesWritten;
        // e.g. "USB DRIVE 16 MHZ"; "ERRORS" once the computer has been told of one
        std::snprintf(label, sizeof(label), logged.hostErrors ? "USB ERRORS %u MHZ" : "USB DRIVE %u MHZ",
                      static_cast<unsigned>(clockHz / 1000000));
        show(screen, clock, label, bytes != lastBytes);
        lastBytes = bytes;
        if (millis() - lastReportMs >= 5000) {
            lastReportMs = millis();
            Serial.printf("usb drive: read %u MB, written %u MB\n",
                          static_cast<unsigned>(bytesRead >> 20),
                          static_cast<unsigned>(bytesWritten >> 20));
        }
        // Short waits, so a callback waiting on recovery isn't held up long.
        for (int i = 0; i < 25 && !ejected; ++i) {
            serveRecovery();
            delay(10);
        }
    }
    logged.ejected = 1;
    Serial.println("USB drive ejected; restarting as a radio.");
    show(screen, clock, "EJECTED", false);
    delay(500);
    // Hand the native port back to USB Serial/JTAG. TinyUSB's switch lives in
    // RTC registers, which a software restart keeps: without this the radio
    // comes back with its native port dead until the next power-off.
    CLEAR_PERI_REG_MASK(RTC_CNTL_USB_CONF_REG,
                        RTC_CNTL_SW_HW_USB_PHY_SEL | RTC_CNTL_SW_USB_PHY_SEL | RTC_CNTL_USB_PAD_ENABLE);
    esp_restart();
}

}  // namespace radio

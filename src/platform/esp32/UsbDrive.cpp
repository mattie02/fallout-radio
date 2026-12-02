#include "platform/esp32/UsbDrive.h"

#include <Arduino.h>
#include <SD.h>
#include <USB.h>
#include <USBMSC.h>

#include <atomic>
#include <cstring>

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

USBMSC msc;
uint8_t drive = 0xFF;

// Set by TinyUSB's task, read by the loop below.
std::atomic<bool> ejected{false};
std::atomic<uint32_t> bytesRead{0};
std::atomic<uint32_t> bytesWritten{0};

// The host moves whole sectors, up to 4 KB per call; `offset` is always 0 then.
int32_t onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t size) {
    if (offset || size % kSector) return -1;
    if (ff_sd_read(drive, static_cast<uint8_t*>(buffer), lba, size / kSector) != RES_OK) return -1;
    bytesRead += size;
    return static_cast<int32_t>(size);
}

int32_t onWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t size) {
    if (offset || size % kSector) return -1;
    if (ff_sd_write(drive, buffer, lba, size / kSector) != RES_OK) return -1;
    bytesWritten += size;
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

bool usbDriveRequested() {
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

    Esp32Storage card;
    if (!card.begin()) {
        Serial.println("USB drive mode: no SD card. Switch off, check the card, try again.");
        for (;;) {
            show(screen, clock, "NO SD CARD", false);
            delay(1000);
        }
    }
    drive = SdDrive::number();
    show(screen, clock, "USB DRIVE", true);
    Serial.println("testing card speeds:");
    const uint32_t hz = pickClock(card);
    if (!SD.numSectors()) {
        Serial.println("USB drive mode: lost the card. Switch off and try again.");
        for (;;) {
            show(screen, clock, "NO SD CARD", false);
            delay(1000);
        }
    }
    Serial.printf("card clock: %u MHz\n", hz / 1000000);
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
    while (!ejected) {
        const uint32_t bytes = bytesRead + bytesWritten;
        show(screen, clock, "USB DRIVE", bytes != lastBytes);
        lastBytes = bytes;
        if (millis() - lastReportMs >= 5000) {
            lastReportMs = millis();
            Serial.printf("usb drive: read %u MB, written %u MB\n",
                          static_cast<unsigned>(bytesRead >> 20),
                          static_cast<unsigned>(bytesWritten >> 20));
        }
        delay(250);
    }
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

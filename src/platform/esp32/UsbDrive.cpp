#include "platform/esp32/UsbDrive.h"

#include <Arduino.h>
#include <SD.h>
#include <USB.h>
#include <USBMSC.h>

#include <atomic>
#include <cstring>

#include "core/CivilTime.h"
#include "platform/esp32/Esp32Platform.h"
#include "platform/esp32/Esp32Tft.h"
#include "platform/esp32/Pins.h"

namespace radio {

namespace {

USBMSC msc;

// Set by TinyUSB's task, read by the loop below.
std::atomic<bool> ejected{false};
std::atomic<uint32_t> bytesRead{0};
std::atomic<uint32_t> bytesWritten{0};

// The host reads and writes whole 512-byte sectors; `offset` is always 0 then.
int32_t onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t size) {
    const uint32_t sector = SD.sectorSize();
    if (offset || !sector) return -1;
    auto* p = static_cast<uint8_t*>(buffer);
    for (uint32_t i = 0; i < size / sector; ++i) {
        if (!SD.readRAW(p + i * sector, lba + i)) return -1;
    }
    bytesRead += size;
    return static_cast<int32_t>(size);
}

int32_t onWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t size) {
    const uint32_t sector = SD.sectorSize();
    if (offset || !sector) return -1;
    for (uint32_t i = 0; i < size / sector; ++i) {
        if (!SD.writeRAW(buffer + i * sector, lba + i)) return -1;
    }
    bytesWritten += size;
    return static_cast<int32_t>(size);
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
    ESP.restart();
    for (;;) {
    }
}

}  // namespace radio

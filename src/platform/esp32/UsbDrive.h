#pragma once

// USB drive mode: hold the encoder button while switching the radio on, and
// the native USB port shows the SD card to the computer as a USB drive, for
// copying new content without taking the card out. The radio doesn't play
// meanwhile. Ejecting the drive on the computer restarts the radio normally.
//
// Normal boots keep the native port as USB Serial/JTAG (commands, debugging);
// only this mode hands the port to TinyUSB.

class Print;

namespace radio {

class Esp32Tft;

// What the last drive session did (card clock, errors, recoveries). Kept
// across the restart that ends it, lost at power-off.
void reportUsbDrive(Print& out);

// True if the encoder button is held down right now (at power-on), or the
// hidden menu asked for drive mode just before restarting.
bool usbDriveRequested();

// From the hidden menu: restarts the board straight into drive mode.
[[noreturn]] void restartAsUsbDrive();

// Runs the drive until the computer ejects it, then restarts the board.
[[noreturn]] void runUsbDrive(Esp32Tft& screen);

}  // namespace radio

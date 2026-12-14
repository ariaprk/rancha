#pragma once
// One BIOS folder per console (R10h): the user's BIOS files live in "<data>/bios/<console>", and before an emulator
// starts, the ones its own BIOS folder does not have yet are copied there (never replacing a file). The rules are in
// core (rancha/bios.h); this file is the real file system for them.
#include <QString>

#include "rancha/bios.h"
#include "rancha/settings.h"

namespace ranchabios {

/// Rancha's BIOS folder: "<data>/bios" (one folder per console inside).
QString root();
/// Rancha's folder for one console, "" when the id is not a plain console id.
QString consoleFolder(const QString& system);
/// This computer, for rancha::emulatorBiosFolder(). `exe` is the emulator program: on Linux a Windows program
/// (through Wine) only gets the folders next to it.
rancha::BiosPlaces places(const QString& exe);
/// The real folder listing for rancha::ListFolder (files only).
rancha::ListFolder listFiles();
/// Copies the BIOS files the emulator of `profile` gets into its own BIOS folder. Returns how many were copied;
/// a file that cannot be copied is only logged (the game still starts).
int copyBeforeStart(const rancha::EmulatorProfile& profile);

}  // namespace ranchabios

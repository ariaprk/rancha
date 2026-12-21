#pragma once
// START WITH THE SYSTEM (R10 tray): one login entry in the user's own autostart place.
// Linux/FreeBSD: the XDG autostart file (~/.config/autostart/rancha.desktop);
// Windows: the Run key of the current user (HKCU\Software\Microsoft\Windows\CurrentVersion\Run).
#include <QString>

namespace Autostart {

/// Writes (or removes) the login entry. `startMinimized` adds --minimized, so Rancha starts hidden
/// (in the tray when "start hidden in the tray" is on, otherwise minimized to the taskbar).
/// Returns false when the entry could not be written or removed.
bool apply(bool enabled, bool startMinimized);

/// The file used on Linux (the desktop entry) or "" on other systems. Used by tests and diagnostics.
QString entryPath();

/// Quoted Exec line for a desktop entry (Desktop Entry Specification).
QString desktopExecQuote(const QString& program);

}  // namespace Autostart

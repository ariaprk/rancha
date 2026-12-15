#pragma once
// Lets the "rancha-pages" QQuickImageProvider (registered once in main.cpp, long before any QML
// object exists) reach the one ReaderBridge instance that is alive right now. Mirrors
// SettingsAccess.h's shared-store pointer: there is only ever one ReaderBridge (owned by the
// LibraryModel singleton) for the app's whole lifetime, so a single pointer is enough - no
// registry, no ids.
class ReaderBridge;

void setActiveReaderBridge(ReaderBridge* bridge);
ReaderBridge* activeReaderBridgeOrNull();

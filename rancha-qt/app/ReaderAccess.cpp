#include "ReaderAccess.h"

namespace {
ReaderBridge* g_activeReaderBridge = nullptr;
}

void setActiveReaderBridge(ReaderBridge* bridge) { g_activeReaderBridge = bridge; }
ReaderBridge* activeReaderBridgeOrNull() { return g_activeReaderBridge; }

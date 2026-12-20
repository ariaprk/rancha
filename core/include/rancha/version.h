#pragma once
// The version of the Qt rewrite (not the Electron app's version).
namespace rancha {
#ifndef RANCHA_VERSION
#define RANCHA_VERSION "2.0.0"
#endif
inline constexpr const char* kVersion = RANCHA_VERSION;
}

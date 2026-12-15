#pragma once

// System info for Settings > Linux gaming and the top of game logs: the OS, kernel, CPU, RAM, GPUs, Vulkan and the
// versions of the gaming tools. The app reads the files and runs the tools; these functions only parse their text,
// so they are the same on every platform and are tested with sample text.

#include <string>
#include <utility>
#include <vector>

namespace rancha {

struct SystemInfo {
  std::string os;        // PRETTY_NAME from /etc/os-release, for example "Arch Linux"
  std::string kernel;    // for example "6.14.2-arch1-1"
  std::string cpu;       // model name, for example "AMD Ryzen 7 5800X 8-Core Processor"
  int cpuThreads = 0;
  long long ramMb = 0;   // total RAM
  std::vector<std::string> gpus;   // "AMD Radeon RX 6700 XT (RADV NAVI22)" or "AMD (amdgpu)" from sysfs
  std::string vulkan;    // highest Vulkan API version a GPU reports, "" when vulkaninfo isn't there
  std::vector<std::pair<std::string, std::string>> tools;  // {"Wine", "wine-9.0"}; "" = not installed
};

// "model name" of the first processor and the number of "processor" entries in /proc/cpuinfo.
std::string cpuFromCpuinfo(const std::string& text);
int threadsFromCpuinfo(const std::string& text);

// MemTotal from /proc/meminfo in MiB, 0 when it isn't there.
long long ramMbFromMeminfo(const std::string& text);

// PRETTY_NAME (else NAME) from /etc/os-release, without quotes.
std::string osFromOsRelease(const std::string& text);

// GPU names and the highest apiVersion from `vulkaninfo --summary`. CPU (llvmpipe) devices are skipped.
std::vector<std::string> gpusFromVulkaninfo(const std::string& text);
std::string vulkanFromVulkaninfo(const std::string& text);

// A GPU from /sys/class/drm/cardN/device/uevent: "AMD (amdgpu)", "NVIDIA (nvidia)", "Intel (i915)"; "" when the
// text has no PCI_ID or DRIVER line.
std::string gpuFromDrmUevent(const std::string& text);

// The first line of a tool's --version output, trimmed and at most 80 characters.
std::string versionLine(const std::string& text);

// Text lines for a log header or a copy button, one "Name: value" per line.
std::vector<std::string> systemInfoLines(const SystemInfo& info);

}  // namespace rancha

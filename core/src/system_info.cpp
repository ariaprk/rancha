#include "rancha/system_info.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace rancha {
namespace {

std::string trim(const std::string& text) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
  return text.substr(begin, end - begin);
}

std::vector<std::string> lines(const std::string& text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    out.push_back(line);
  }
  return out;
}

// "key  : value" or "key = value" split at the first separator; false when the line has none.
bool split(const std::string& line, char separator, std::string& key, std::string& value) {
  const std::size_t at = line.find(separator);
  if (at == std::string::npos) return false;
  key = trim(line.substr(0, at));
  value = trim(line.substr(at + 1));
  return true;
}

std::string unquote(std::string value) {
  if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front())
    value = value.substr(1, value.size() - 2);
  return value;
}

// "1.3.278" as numbers, so 1.10 sorts after 1.9.
std::vector<int> versionParts(const std::string& version) {
  std::vector<int> parts;
  int number = 0;
  bool any = false;
  for (const char c : version) {
    if (std::isdigit(static_cast<unsigned char>(c))) {
      number = std::min(number * 10 + (c - '0'), 1000000);
      any = true;
    } else if (c == '.') {
      parts.push_back(number);
      number = 0;
    } else {
      break;
    }
  }
  if (any) parts.push_back(number);
  return parts;
}

struct VulkanDevice {
  std::string api;
  std::string type;
  std::string name;
};

std::vector<VulkanDevice> vulkanDevices(const std::string& text) {
  std::vector<VulkanDevice> devices;
  bool inDevice = false;
  for (const std::string& raw : lines(text)) {
    const std::string line = trim(raw);
    // A device block starts with "GPU0:", "GPU1:" and so on.
    if (line.size() >= 5 && line.compare(0, 3, "GPU") == 0 && line.back() == ':' &&
        std::all_of(line.begin() + 3, line.end() - 1, [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) {
      devices.emplace_back();
      inDevice = true;
      continue;
    }
    if (!inDevice || devices.empty()) continue;
    std::string key, value;
    if (!split(line, '=', key, value)) continue;
    if (key == "apiVersion") devices.back().api = value;
    else if (key == "deviceType") devices.back().type = value;
    else if (key == "deviceName") devices.back().name = value;
  }
  return devices;
}

bool isCpuDevice(const VulkanDevice& device) {
  return device.type.find("CPU") != std::string::npos || device.name.find("llvmpipe") != std::string::npos;
}

}  // namespace

std::string cpuFromCpuinfo(const std::string& text) {
  for (const std::string& line : lines(text)) {
    std::string key, value;
    if (split(line, ':', key, value) && key == "model name" && !value.empty()) return value;
  }
  return {};
}

int threadsFromCpuinfo(const std::string& text) {
  int count = 0;
  for (const std::string& line : lines(text)) {
    std::string key, value;
    if (split(line, ':', key, value) && key == "processor") ++count;
  }
  return count;
}

long long ramMbFromMeminfo(const std::string& text) {
  for (const std::string& line : lines(text)) {
    std::string key, value;
    if (!split(line, ':', key, value) || key != "MemTotal") continue;
    long long kb = 0;
    for (const char c : value) {
      if (!std::isdigit(static_cast<unsigned char>(c))) break;
      if (kb > 1000000000000LL) return 0;  // not a real machine
      kb = kb * 10 + (c - '0');
    }
    return kb / 1024;
  }
  return 0;
}

std::string osFromOsRelease(const std::string& text) {
  std::string name;
  for (const std::string& line : lines(text)) {
    std::string key, value;
    if (!split(line, '=', key, value)) continue;
    if (key == "PRETTY_NAME" && !unquote(value).empty()) return unquote(value);
    if (key == "NAME") name = unquote(value);
  }
  return name;
}

std::vector<std::string> gpusFromVulkaninfo(const std::string& text) {
  std::vector<std::string> gpus;
  for (const VulkanDevice& device : vulkanDevices(text)) {
    if (device.name.empty() || isCpuDevice(device)) continue;
    if (std::find(gpus.begin(), gpus.end(), device.name) == gpus.end()) gpus.push_back(device.name);
  }
  return gpus;
}

std::string vulkanFromVulkaninfo(const std::string& text) {
  std::string best;
  for (const VulkanDevice& device : vulkanDevices(text)) {
    if (device.api.empty() || versionParts(device.api).empty() || isCpuDevice(device)) continue;
    if (best.empty() || versionParts(device.api) > versionParts(best)) best = device.api;
  }
  return best;
}

std::string gpuFromDrmUevent(const std::string& text) {
  std::string driver, vendorId;
  for (const std::string& line : lines(text)) {
    std::string key, value;
    if (!split(line, '=', key, value)) continue;
    if (key == "DRIVER") driver = value;
    else if (key == "PCI_ID") vendorId = value.substr(0, value.find(':'));
  }
  if (driver.empty() && vendorId.empty()) return {};
  std::transform(vendorId.begin(), vendorId.end(), vendorId.begin(),
                 [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  std::string vendor = vendorId == "1002"   ? "AMD"
                       : vendorId == "10DE" ? "NVIDIA"
                       : vendorId == "8086" ? "Intel"
                       : vendorId.empty()   ? "GPU"
                                            : "PCI " + vendorId;
  return driver.empty() ? vendor : vendor + " (" + driver + ")";
}

std::string versionLine(const std::string& text) {
  for (const std::string& line : lines(text)) {
    std::string value = trim(line);
    if (value.empty()) continue;
    if (value.size() > 80) value = value.substr(0, 80);
    return value;
  }
  return {};
}

std::vector<std::string> systemInfoLines(const SystemInfo& info) {
  const auto orUnknown = [](const std::string& value) { return value.empty() ? std::string("unknown") : value; };
  std::vector<std::string> out;
  out.push_back("OS: " + orUnknown(info.os));
  out.push_back("Kernel: " + orUnknown(info.kernel));
  std::string cpu = orUnknown(info.cpu);
  if (info.cpuThreads > 0) cpu += " (" + std::to_string(info.cpuThreads) + " threads)";
  out.push_back("CPU: " + cpu);
  out.push_back("RAM: " + (info.ramMb > 0 ? std::to_string(info.ramMb) + " MiB" : std::string("unknown")));
  if (info.gpus.empty()) out.push_back("GPU: unknown");
  for (const std::string& gpu : info.gpus) out.push_back("GPU: " + gpu);
  out.push_back("Vulkan: " + (info.vulkan.empty() ? std::string("not found") : info.vulkan));
  for (const auto& [name, version] : info.tools)
    out.push_back(name + ": " + (version.empty() ? std::string("not installed") : version));
  return out;
}

}  // namespace rancha

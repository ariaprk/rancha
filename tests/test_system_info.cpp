// Tests for the system info parsers (core/src/system_info.cpp), with sample text from real machines.
#include <string>
#include <vector>

#include "check.h"
#include "rancha/system_info.h"

void testSystemInfo() {
  using namespace rancha;

  // /proc/cpuinfo
  const std::string cpuinfo =
      "processor\t: 0\nvendor_id\t: AuthenticAMD\nmodel name\t: AMD Ryzen 7 5800X 8-Core Processor\n\n"
      "processor\t: 1\nmodel name\t: AMD Ryzen 7 5800X 8-Core Processor\n\nprocessor\t: 2\n";
  CHECK(cpuFromCpuinfo(cpuinfo) == "AMD Ryzen 7 5800X 8-Core Processor");
  CHECK(threadsFromCpuinfo(cpuinfo) == 3);
  CHECK(cpuFromCpuinfo("").empty());
  CHECK(threadsFromCpuinfo("garbage") == 0);

  // /proc/meminfo
  CHECK(ramMbFromMeminfo("MemTotal:       32768000 kB\nMemFree:  100 kB\n") == 32000);
  CHECK(ramMbFromMeminfo("MemFree: 100 kB\n") == 0);
  CHECK(ramMbFromMeminfo("MemTotal: 99999999999999999999999 kB\n") == 0);

  // /etc/os-release
  CHECK(osFromOsRelease("NAME=\"Arch Linux\"\nPRETTY_NAME=\"Arch Linux\"\nID=arch\n") == "Arch Linux");
  CHECK(osFromOsRelease("NAME='Fedora Linux'\nID=fedora\n") == "Fedora Linux");
  CHECK(osFromOsRelease("PRETTY_NAME=\"\"\nNAME=Debian\n") == "Debian");
  CHECK(osFromOsRelease("").empty());

  // vulkaninfo --summary
  const std::string vk =
      "Devices:\n========\nGPU0:\n\tapiVersion         = 1.3.278\n\tdriverVersion      = 24.0.5\n"
      "\tdeviceType         = PHYSICAL_DEVICE_TYPE_DISCRETE_GPU\n\tdeviceName         = AMD Radeon RX 6700 XT (RADV NAVI22)\n"
      "GPU1:\n\tapiVersion         = 1.3.289\n\tdeviceType         = PHYSICAL_DEVICE_TYPE_CPU\n"
      "\tdeviceName         = llvmpipe (LLVM 17.0.6, 256 bits)\n"
      "GPU2:\n\tapiVersion         = 1.10.0\n\tdeviceType         = PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU\n"
      "\tdeviceName         = Intel(R) UHD Graphics 630\n";
  const std::vector<std::string> gpus = gpusFromVulkaninfo(vk);
  CHECK(gpus.size() == 2);
  CHECK(gpus.size() == 2 && gpus[0] == "AMD Radeon RX 6700 XT (RADV NAVI22)");
  CHECK(gpus.size() == 2 && gpus[1] == "Intel(R) UHD Graphics 630");
  CHECK(vulkanFromVulkaninfo(vk) == "1.10.0");  // llvmpipe skipped; 1.10 after 1.3
  CHECK(gpusFromVulkaninfo("").empty());
  CHECK(vulkanFromVulkaninfo("apiVersion = 1.3.0\n").empty());  // outside a GPU block

  // /sys/class/drm/cardN/device/uevent
  CHECK(gpuFromDrmUevent("DRIVER=amdgpu\nPCI_CLASS=30000\nPCI_ID=1002:73DF\n") == "AMD (amdgpu)");
  CHECK(gpuFromDrmUevent("DRIVER=nvidia\nPCI_ID=10de:2484\n") == "NVIDIA (nvidia)");
  CHECK(gpuFromDrmUevent("PCI_ID=8086:3E92\n") == "Intel");
  CHECK(gpuFromDrmUevent("DRIVER=virtio\nPCI_ID=1AF4:1050\n") == "PCI 1AF4 (virtio)");
  CHECK(gpuFromDrmUevent("MAJOR=226\n").empty());

  // --version output
  CHECK(versionLine("\n  wine-9.0 (Staging)  \nmore\n") == "wine-9.0 (Staging)");
  CHECK(versionLine(std::string(200, 'x')).size() == 80);
  CHECK(versionLine("").empty());

  // Lines for the log header
  SystemInfo info;
  info.os = "Arch Linux";
  info.cpu = "Ryzen";
  info.cpuThreads = 16;
  info.ramMb = 32000;
  info.tools = {{"Wine", "wine-9.0"}, {"gamescope", ""}};
  const std::vector<std::string> out = systemInfoLines(info);
  CHECK(out.size() == 8);
  CHECK(out.size() == 8 && out[0] == "OS: Arch Linux");
  CHECK(out.size() == 8 && out[1] == "Kernel: unknown");
  CHECK(out.size() == 8 && out[2] == "CPU: Ryzen (16 threads)");
  CHECK(out.size() == 8 && out[3] == "RAM: 32000 MiB");
  CHECK(out.size() == 8 && out[4] == "GPU: unknown");
  CHECK(out.size() == 8 && out[5] == "Vulkan: not found");
  CHECK(out.size() == 8 && out[6] == "Wine: wine-9.0");
  CHECK(out.size() == 8 && out[7] == "gamescope: not installed");
}

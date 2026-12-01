// fl-sysinfo: parsers, and the pages read from a made-up /proc and /sys tree
#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>
#include <fstream>
#include <string>

#include "sysinfo.h"
#include "test.h"

static std::string g_root;

static void put(const std::string &rel, const std::string &text) {
  std::string path = g_root + rel;
  for (size_t i = 1; i < path.size(); i++)
    if (path[i] == '/') mkdir(path.substr(0, i).c_str(), 0755);
  std::ofstream(path) << text;
}

static const sysinfo::Row *row(const sysinfo::Page &p, const std::string &group, const std::string &key) {
  for (auto &g : p.groups)
    if (group.empty() || g.title == group)
      for (auto &r : g.rows)
        if (r.key == key) return &r;
  return nullptr;
}
static std::string val(const sysinfo::Page &p, const std::string &group, const std::string &key) {
  const sysinfo::Row *r = row(p, group, key);
  return r ? r->value : "<none>";
}

static void test_parsers() {
  auto os = sysinfo::parse_os_release("NAME=\"Arch Linux\"\n# comment\nPRETTY_NAME='Arch Linux'\nID=arch\n");
  CHECK_EQ(os["NAME"], std::string("Arch Linux"));
  CHECK_EQ(os["PRETTY_NAME"], std::string("Arch Linux"));
  CHECK_EQ(os["ID"], std::string("arch"));

  auto ci = sysinfo::parse_cpuinfo("processor\t: 0\nvendor_id\t: GenuineIntel\nmodel name\t: Intel(R) Core(TM)   i5\n"
                                   "cpu MHz\t\t: 2400.000\nflags\t\t: fpu vmx sse\n\nprocessor\t: 1\nmodel name\t: x\n");
  CHECK_EQ(ci.logical, 2);
  CHECK_EQ(ci.model, std::string("Intel(R) Core(TM) i5"));
  CHECK_EQ(ci.vendor, std::string("GenuineIntel"));
  CHECK_EQ(ci.flags, std::string("fpu vmx sse"));
  CHECK_NEAR(ci.mhz, 2400.0);

  auto mi = sysinfo::parse_meminfo("MemTotal:       16000000 kB\nHugePages_Total:       4\n");
  CHECK_EQ(mi["MemTotal"], 16000000ull * 1024);
  CHECK_EQ(mi["HugePages_Total"], 4ull);

  CHECK_EQ(sysinfo::count_cpu_list("0-3,8-11"), 8);
  CHECK_EQ(sysinfo::count_cpu_list("5"), 1);
  CHECK_EQ(sysinfo::count_cpu_list(""), 0);
  CHECK_EQ(sysinfo::parse_cache_size("48K"), 48ull << 10);
  CHECK_EQ(sysinfo::parse_cache_size("8M\n"), 8ull << 20);
  CHECK_EQ(sysinfo::format_khz(2400000), std::string("2.40 GHz"));
  CHECK_EQ(sysinfo::format_khz(800000), std::string("800 MHz"));
  CHECK_EQ(sysinfo::format_uptime(93784), std::string("1 day, 2 hours"));
  CHECK_EQ(sysinfo::format_uptime(3720), std::string("1 hour, 2 minutes"));
  CHECK_EQ(sysinfo::format_uptime(5), std::string("less than a minute"));
  CHECK_EQ(sysinfo::battery_health(45000000, 50000000), 90);
  CHECK_EQ(sysinfo::battery_health(1, 0), 0);
  CHECK_EQ(sysinfo::pci_class_name(0x030000), std::string("VGA compatible controller"));
  CHECK_EQ(sysinfo::pci_class_name(0x010802), std::string("NVMe controller"));

  sysinfo::IdDatabase db;
  db.parse("# pci.ids\n8086  Intel Corporation\n\t1234  Some GPU\n\t\t1028 0001  subsystem\n"
           "10de  NVIDIA Corporation\n\t2504  GA106\nC 00  Unclassified device\n\t00  Non-VGA\n");
  CHECK_EQ(db.vendor(0x8086), std::string("Intel Corporation"));
  CHECK_EQ(db.device(0x8086, 0x1234), std::string("Some GPU"));
  CHECK_EQ(db.device(0x10de, 0x2504), std::string("GA106"));
  CHECK_EQ(db.device(0x8086, 0x1028), std::string("")); // a subsystem line is not a device
  CHECK_EQ(db.vendor(0x0000), std::string(""));
}

static void test_pages() {
  char tmpl[] = "/tmp/fl-sysinfo-test.XXXXXX";
  g_root = mkdtemp(tmpl);
  put("/etc/os-release", "PRETTY_NAME=\"Test OS 1.0\"\n");
  put("/proc/cpuinfo", "processor\t: 0\nvendor_id\t: AuthenticAMD\nmodel name\t: AMD Test 8-Core\nflags\t\t: svm\n"
                       "processor\t: 1\nprocessor\t: 2\nprocessor\t: 3\n");
  put("/proc/meminfo", "MemTotal:        8388608 kB\nMemAvailable:    4194304 kB\nSwapTotal:       0 kB\n");
  put("/proc/uptime", "3720.5 100.0\n");
  put("/proc/sys/kernel/osrelease", "6.99.0-test\n");
  put("/sys/class/dmi/id/sys_vendor", "Test Vendor\n");
  put("/sys/class/dmi/id/product_name", "To be filled by O.E.M.\n");
  // 2 cores with 2 threads each
  for (int c = 0; c < 4; c++) {
    std::string d = "/sys/devices/system/cpu/cpu" + std::to_string(c);
    put(d + "/topology/physical_package_id", "0\n");
    put(d + "/topology/core_id", std::to_string(c / 2) + "\n");
    put(d + "/cpufreq/scaling_cur_freq", "1800000\n");
  }
  put("/sys/devices/system/cpu/online", "0-3\n");
  put("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_min_freq", "400000\n");
  put("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq", "4200000\n");
  put("/sys/devices/system/cpu/cpu0/cache/index0/level", "1\n");
  put("/sys/devices/system/cpu/cpu0/cache/index0/type", "Data\n");
  put("/sys/devices/system/cpu/cpu0/cache/index0/size", "32K\n");
  put("/sys/devices/system/cpu/cpu0/cache/index0/shared_cpu_list", "0-1\n");
  put("/sys/devices/system/cpu/cpu0/cache/index3/level", "3\n");
  put("/sys/devices/system/cpu/cpu0/cache/index3/type", "Unified\n");
  put("/sys/devices/system/cpu/cpu0/cache/index3/size", "16384K\n");
  put("/sys/devices/system/cpu/cpu0/cache/index3/shared_cpu_list", "0-3\n");
  put("/sys/devices/system/cpu/vulnerabilities/spectre_v1", "Mitigation: usercopy\n");
  put("/sys/class/power_supply/BAT0/type", "Battery\n");
  put("/sys/class/power_supply/BAT0/capacity", "77\n");
  put("/sys/class/power_supply/BAT0/status", "Discharging\n");
  put("/sys/class/power_supply/BAT0/energy_full", "45000000\n");
  put("/sys/class/power_supply/BAT0/energy_full_design", "50000000\n");
  put("/sys/class/power_supply/BAT0/cycle_count", "123\n");
  put("/sys/class/power_supply/hidpp_battery_0/type", "Battery\n");
  put("/sys/class/power_supply/hidpp_battery_0/scope", "Device\n");
  put("/sys/class/power_supply/AC/type", "Mains\n");
  put("/sys/class/power_supply/AC/online", "1\n");
  put("/sys/class/hwmon/hwmon0/name", "coretemp\n");
  put("/sys/class/hwmon/hwmon0/temp1_input", "45500\n");
  put("/sys/class/hwmon/hwmon0/temp1_label", "Package id 0\n");
  put("/sys/class/hwmon/hwmon0/temp2_input", "40000\n");
  put("/sys/class/hwmon/hwmon1/name", "fan\n");
  put("/sys/class/hwmon/hwmon1/fan1_input", "1200\n");
  put("/sys/block/sda/size", "976773168\n");
  put("/sys/block/sda/queue/rotational", "1\n");
  put("/sys/block/sda/device/model", "TEST DISK\n");
  put("/sys/block/loop0/size", "100\n");
  put("/sys/class/net/eth0/operstate", "up\n");
  put("/sys/class/net/eth0/address", "00:11:22:33:44:55\n");
  put("/sys/class/net/eth0/speed", "1000\n");
  put("/sys/class/net/eth0/device/vendor", "0x8086\n");
  put("/sys/class/net/lo/operstate", "unknown\n");

  sysinfo::Page o = sysinfo::overview(g_root);
  CHECK_EQ(val(o, "System", "Operating system"), std::string("Test OS 1.0"));
  CHECK_EQ(val(o, "System", "Computer"), std::string("Test Vendor")); // the placeholder product is left out
  CHECK_EQ(val(o, "System", "Kernel"), std::string("6.99.0-test"));
  CHECK_EQ(val(o, "System", "Running for"), std::string("1 hour, 2 minutes"));
  CHECK_EQ(val(o, "Hardware", "Processor"), std::string("AMD Test 8-Core × 4"));
  CHECK_EQ(val(o, "Hardware", "Memory"), std::string("8.0 GiB"));

  sysinfo::Page p = sysinfo::processor(g_root);
  CHECK_EQ(val(p, "Processor", "Vendor"), std::string("AMD"));
  CHECK_EQ(val(p, "Processor", "Cores"), std::string("2"));
  CHECK_EQ(val(p, "Processor", "Threads"), std::string("4"));
  CHECK_EQ(val(p, "Processor", "Virtualization"), std::string("AMD-V"));
  CHECK_EQ(val(p, "Speed", "Range"), std::string("400 MHz – 4.20 GHz"));
  CHECK_EQ(val(p, "Speed", "CPU 3"), std::string("1.80 GHz"));
  CHECK_EQ(val(p, "Caches", "L1 data"), std::string("32 KiB × 2"));
  CHECK_EQ(val(p, "Caches", "L3"), std::string("16 MiB"));
  CHECK_EQ(val(p, "Security", "spectre v1"), std::string("Mitigation: usercopy"));

  sysinfo::Page m = sysinfo::memory(g_root);
  CHECK_EQ(val(m, "Memory", "In use"), std::string("4.0 GiB (50%)"));
  CHECK_EQ(val(m, "Swap", "Total"), std::string("none"));

  sysinfo::Page pw = sysinfo::power(g_root);
  CHECK_EQ(val(pw, "Battery BAT0", "Charge"), std::string("77%"));
  CHECK_EQ(val(pw, "Battery BAT0", "Health"), std::string("90% (45.0 of 50.0 Wh)"));
  CHECK_EQ(val(pw, "Battery BAT0", "Charge cycles"), std::string("123"));
  CHECK_EQ(val(pw, "Power supply AC", "Plugged in"), std::string("yes"));
  CHECK_EQ(val(pw, "Sensors: coretemp", "Package id 0"), std::string("45.5 °C"));
  CHECK_EQ(val(pw, "Sensors: coretemp", "Temperature 2"), std::string("40.0 °C"));
  CHECK_EQ(val(pw, "Sensors: fan", "Fan 1"), std::string("1200 rpm"));
  bool mouse = false;
  for (auto &g : pw.groups) mouse = mouse || g.title.find("hidpp") != std::string::npos;
  CHECK(!mouse); // a device's own battery is not the computer's

  sysinfo::Page s = sysinfo::storage(g_root);
  CHECK_EQ(s.groups.size(), (size_t)1); // the loop device is left out
  CHECK_EQ(s.groups[0].title, std::string("/dev/sda — TEST DISK"));
  CHECK_EQ(val(s, "", "Kind"), std::string("Hard disk"));
  CHECK_EQ(val(s, "", "Size"), std::string("500 GB (466 GiB)"));

  sysinfo::Page n = sysinfo::network(g_root);
  CHECK_EQ(n.groups.size(), (size_t)1); // not lo
  CHECK_EQ(val(n, "eth0", "Kind"), std::string("Wired"));
  CHECK_EQ(val(n, "eth0", "Speed"), std::string("1 Gbit/s"));
  CHECK_EQ(val(n, "eth0", "Hardware address"), std::string("00:11:22:33:44:55"));

  std::string rep = sysinfo::report({o, pw});
  CHECK(rep.find("Overview\n========\n") != std::string::npos);
  CHECK(rep.find("  Operating system  Test OS 1.0\n") != std::string::npos);
  CHECK_EQ(sysinfo::page("nothing", g_root).groups.size(), (size_t)0);
  CHECK_EQ(sysinfo::page_ids().size(), (size_t)9);
  std::string cmd = "rm -rf '" + g_root + "'";
  if (system(cmd.c_str()) != 0) fprintf(stderr, "could not remove %s\n", g_root.c_str());
}

static std::string row(const sysinfo::Group &g, const std::string &k) {
  for (auto &r : g.rows)
    if (r.key == k) return r.value;
  return "";
}

static void test_graphics_tools() {
  const char *egl =
      "GBM platform:\nEGL API version: 1.5\n"
      "Wayland platform:\nEGL API version: 1.5\nEGL vendor string: Mesa Project\nEGL version string: 1.5\n"
      "OpenGL core profile vendor: Intel\nOpenGL core profile renderer: Mesa Intel(R) UHD Graphics 620 (KBL GT2)\n"
      "OpenGL core profile version: 4.6 (Core Profile) Mesa 24.2.8\n"
      "OpenGL core profile shading language version: 4.60\n"
      "OpenGL ES profile version: OpenGL ES 3.2 Mesa 24.2.8\n"
      "Device platform:\nOpenGL core profile renderer: llvmpipe (LLVM 19.1.4, 256 bits)\n";
  sysinfo::Group g = sysinfo::parse_eglinfo(egl);
  CHECK_EQ(row(g, "Renderer"), std::string("Mesa Intel(R) UHD Graphics 620 (KBL GT2)"));
  CHECK_EQ(row(g, "OpenGL"), std::string("4.6 (Core Profile) Mesa 24.2.8"));
  CHECK_EQ(row(g, "OpenGL ES"), std::string("OpenGL ES 3.2 Mesa 24.2.8"));
  CHECK_EQ(row(g, "EGL"), std::string("1.5 (Mesa Project)"));
  const char *glx =
      "name of display: :0\ndirect rendering: Yes\nExtended renderer info (GLX_MESA_query_renderer):\n"
      "    Vendor: AMD (0x1002)\n    Accelerated: yes\n    Video memory: 8192MB\n"
      "OpenGL vendor string: AMD\nOpenGL renderer string: AMD Radeon RX 6600 (radeonsi, navi23, LLVM 19.1.4)\n"
      "OpenGL core profile version string: 4.6 (Core Profile) Mesa 24.2.8\n"
      "OpenGL version string: 4.6 (Compatibility Profile) Mesa 24.2.8\n";
  g = sysinfo::parse_glxinfo(glx);
  CHECK_EQ(row(g, "Renderer"), std::string("AMD Radeon RX 6600 (radeonsi, navi23, LLVM 19.1.4)"));
  CHECK_EQ(row(g, "Direct rendering"), std::string("Yes"));
  CHECK_EQ(row(g, "Video memory"), std::string("8192MB"));
  CHECK_EQ(row(g, "OpenGL"), std::string("4.6 (Core Profile) Mesa 24.2.8"));
  const char *vk =
      "==========\nVULKANINFO\n==========\n\nVulkan Instance Version: 1.3.290\n\n"
      "Devices:\n========\nGPU0:\n\tapiVersion         = 1.3.289\n\tdriverVersion      = 24.2.8\n"
      "\tdeviceType         = PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU\n"
      "\tdeviceName         = Intel(R) UHD Graphics 620 (KBL GT2)\n"
      "\tdriverName         = Intel open-source Mesa driver\n\tdriverInfo         = Mesa 24.2.8\n"
      "\tconformanceVersion = 1.3.6.0\n"
      "GPU1:\n\tapiVersion         = 1.3.289\n\tdeviceType         = PHYSICAL_DEVICE_TYPE_CPU\n"
      "\tdeviceName         = llvmpipe (LLVM 19.1.4, 256 bits)\n\tdriverName         = llvmpipe\n";
  auto v = sysinfo::parse_vulkaninfo(vk);
  CHECK_EQ(v.size(), (size_t)2);
  if (v.size() == 2) {
    CHECK_EQ(v[0].title, std::string("Vulkan: Intel(R) UHD Graphics 620 (KBL GT2)"));
    CHECK_EQ(row(v[0], "Type"), std::string("Integrated GPU"));
    CHECK_EQ(row(v[0], "Driver version"), std::string("Mesa 24.2.8"));
    CHECK_EQ(row(v[0], "Loader (instance)"), std::string("1.3.290"));
    CHECK_EQ(row(v[1], "Type"), std::string("Software (processor)"));
  }
  CHECK_EQ(sysinfo::describe_renderer("pixman"), std::string("Software (processor)"));
}

static const char *kDmidecode =
    "# dmidecode 3.6\n"
    "Getting SMBIOS data from sysfs.\n"
    "SMBIOS 3.3.0 present.\n"
    "\n"
    "Handle 0x0000, DMI type 0, 26 bytes\n"
    "BIOS Information\n"
    "\tVendor: American Megatrends Inc.\n"
    "\tVersion: 1.20\n"
    "\tRelease Date: 07/16/2021\n"
    "\tROM Size: 16 MB\n"
    "\tCharacteristics:\n"
    "\t\tPCI is supported\n"
    "\t\tBIOS is upgradeable\n"
    "\tBIOS Revision: 5.17\n"
    "\n"
    "Handle 0x0001, DMI type 1, 27 bytes\n"
    "System Information\n"
    "\tManufacturer: Micro-Star International Co., Ltd.\n"
    "\tProduct Name: MS-7C56\n"
    "\tVersion: To Be Filled By O.E.M.\n"
    "\tSerial Number: SN-12345\n"
    "\tUUID: 03000200-0400-0500-0006-000700080009\n"
    "\tWake-up Type: Power Switch\n"
    "\tSKU Number: Default string\n"
    "\n"
    "Handle 0x0002, DMI type 2, 15 bytes\n"
    "Base Board Information\n"
    "\tManufacturer: Micro-Star International Co., Ltd.\n"
    "\tProduct Name: B550-A PRO (MS-7C56)\n"
    "\tVersion: 2.0\n"
    "\tSerial Number: BOARD-SN\n"
    "\n"
    "Handle 0x0003, DMI type 3, 22 bytes\n"
    "Chassis Information\n"
    "\tManufacturer: Micro-Star International Co., Ltd.\n"
    "\tType: Desktop\n"
    "\tAsset Tag: To Be Filled By O.E.M.\n"
    "\n"
    "Handle 0x0010, DMI type 4, 48 bytes\n"
    "Processor Information\n"
    "\tSocket Designation: AM4\n"
    "\tVersion: AMD Ryzen 7 5800X 8-Core Processor            \n"
    "\tMax Speed: 4850 MHz\n"
    "\tCore Count: 8\n"
    "\tThread Count: 16\n"
    "\tStatus: Populated, Enabled\n"
    "\tUpgrade: Socket AM4\n"
    "\n"
    "Handle 0x0011, DMI type 4, 48 bytes\n"
    "Processor Information\n"
    "\tSocket Designation: CPU2\n"
    "\tStatus: Unpopulated\n"
    "\n"
    "Handle 0x0012, DMI type 7, 27 bytes\n"
    "Cache Information\n"
    "\tSocket Designation: L2 - Cache\n"
    "\tOperational Mode: Write Back\n"
    "\tInstalled Size: 4 MB\n"
    "\tSystem Type: Unified\n"
    "\tAssociativity: 8-way Set-associative\n"
    "\n"
    "Handle 0x0013, DMI type 7, 27 bytes\n"
    "Cache Information\n"
    "\tSocket Designation: L1 - Cache\n"
    "\tInstalled Size: 512 kB\n"
    "\tSystem Type: Data\n"
    "\tAssociativity: 8-way Set-associative\n"
    "\n"
    "Handle 0x0020, DMI type 9, 17 bytes\n"
    "System Slot Information\n"
    "\tDesignation: PCIE1\n"
    "\tType: x16 PCI Express 4 x16\n"
    "\tCurrent Usage: In Use\n"
    "\n"
    "Handle 0x0030, DMI type 16, 23 bytes\n"
    "Physical Memory Array\n"
    "\tLocation: System Board Or Motherboard\n"
    "\tUse: System Memory\n"
    "\tError Correction Type: None\n"
    "\tMaximum Capacity: 128 GB\n"
    "\tNumber Of Devices: 4\n"
    "\n"
    "Handle 0x0031, DMI type 16, 23 bytes\n"
    "Physical Memory Array\n"
    "\tUse: Flash Memory\n"
    "\tMaximum Capacity: 16 MB\n"
    "\n"
    "Handle 0x0040, DMI type 17, 92 bytes\n"
    "Memory Device\r\n"
    "\tSize: 16 GB\n"
    "\tForm Factor: DIMM\n"
    "\tLocator: DIMM 1\n"
    "\tBank Locator: P0 CHANNEL A\n"
    "\tType: DDR4\n"
    "\tType Detail: Synchronous Unbuffered (Unregistered)\n"
    "\tSpeed: 3200 MT/s\n"
    "\tManufacturer: Unknown\n"
    "\tSerial Number: 00000000\n"
    "\tPart Number: F4-3200C16-16GVK     \n"
    "\tConfigured Memory Speed: 3200 MT/s\n"
    "\n"
    "Handle 0x0041, DMI type 17, 92 bytes\n"
    "Memory Device\n"
    "\tSize: No Module Installed\n"
    "\tLocator: DIMM 2\n"
    "\tBank Locator: P0 CHANNEL A\n"
    "\n";

static const sysinfo::Group *group(const std::vector<sysinfo::Group> &gs, const std::string &title) {
  for (auto &g : gs)
    if (g.title == title) return &g;
  return nullptr;
}
static std::string gval(const std::vector<sysinfo::Group> &gs, const std::string &title, const std::string &key) {
  const sysinfo::Group *g = group(gs, title);
  if (!g) return "<no group>";
  for (auto &r : g->rows)
    if (r.key == key) return r.value;
  return "<none>";
}

static void test_dmidecode() {
  auto gs = sysinfo::parse_dmidecode(kDmidecode);
  CHECK_EQ(gval(gs, "BIOS", "Vendor"), std::string("American Megatrends Inc."));
  CHECK_EQ(gval(gs, "BIOS", "Revision"), std::string("5.17"));
  CHECK_EQ(gval(gs, "BIOS", "PCI is supported"), std::string("<none>")); // list items are left out
  CHECK_EQ(gval(gs, "System", "Product"), std::string("MS-7C56"));
  CHECK_EQ(gval(gs, "System", "Version"), std::string("<none>")); // placeholder
  CHECK_EQ(gval(gs, "System", "SKU"), std::string("<none>"));
  CHECK_EQ(gval(gs, "System", "Serial number"), std::string("<none>")); // hidden by default
  CHECK_EQ(gval(gs, "System", "UUID"), std::string("<none>"));
  CHECK_EQ(gval(gs, "Mainboard", "Product"), std::string("B550-A PRO (MS-7C56)"));
  CHECK_EQ(gval(gs, "Chassis", "Type"), std::string("Desktop"));
  CHECK_EQ(gval(gs, "Processor (AM4)", "Model"), std::string("AMD Ryzen 7 5800X 8-Core Processor"));
  CHECK_EQ(gval(gs, "Processor (AM4)", "Threads"), std::string("16"));
  CHECK_EQ(gval(gs, "Processor (CPU2)", "Status"), std::string("Empty socket"));
  CHECK_EQ(gval(gs, "Caches", "L2 - Cache"), std::string("4 MB, 8-way Set-associative, Write Back"));
  CHECK_EQ(gval(gs, "Caches", "L1 - Cache"), std::string("512 kB, 8-way Set-associative, Data"));
  CHECK_EQ(gval(gs, "Expansion slots", "PCIE1"), std::string("x16 PCI Express 4 x16, In Use"));
  // the system memory array, not the flash one; the empty slot joins it
  CHECK_EQ(gval(gs, "Memory", "Maximum capacity"), std::string("128 GB"));
  CHECK_EQ(gval(gs, "Memory", "Slots"), std::string("4"));
  CHECK_EQ(gval(gs, "Memory", "Error correction"), std::string("<none>"));
  CHECK_EQ(gval(gs, "Memory", "DIMM 2 / P0 CHANNEL A"), std::string("Empty"));
  const std::string m = "Memory module (DIMM 1 / P0 CHANNEL A)";
  CHECK_EQ(gval(gs, m, "Size"), std::string("16 GB"));
  CHECK_EQ(gval(gs, m, "Type"), std::string("DDR4 Synchronous Unbuffered (Unregistered)"));
  CHECK_EQ(gval(gs, m, "Part number"), std::string("F4-3200C16-16GVK"));
  CHECK_EQ(gval(gs, m, "Manufacturer"), std::string("<none>"));
  CHECK(!group(gs, "Memory module (DIMM 2 / P0 CHANNEL A)"));
  int mem_groups = 0;
  for (auto &g : gs) mem_groups += g.title == "Memory";
  CHECK_EQ(mem_groups, 1);

  // serial numbers on request (placeholders still left out)
  auto ss = sysinfo::parse_dmidecode(kDmidecode, true);
  CHECK_EQ(gval(ss, "System", "Serial number"), std::string("SN-12345"));
  CHECK_EQ(gval(ss, "System", "UUID"), std::string("03000200-0400-0500-0006-000700080009"));
  CHECK_EQ(gval(ss, "Mainboard", "Serial number"), std::string("BOARD-SN"));
  CHECK_EQ(gval(ss, "Chassis", "Asset tag"), std::string("<none>"));
  CHECK_EQ(gval(ss, m, "Serial number"), std::string("<none>"));

  // nothing usable: no groups (dmidecode's message when it may not read the tables)
  CHECK(sysinfo::parse_dmidecode("# dmidecode 3.6\n/sys/firmware/dmi/tables/smbios_entry_point: Permission denied\n")
            .empty());
  CHECK(sysinfo::parse_dmidecode("").empty());

  // the page: /sys/class/dmi/id until dmidecode's text is there
  char tmpl[] = "/tmp/fl-sysinfo-dmi.XXXXXX";
  g_root = mkdtemp(tmpl);
  put("/sys/class/dmi/id/board_vendor", "Board Maker\n");
  put("/sys/class/dmi/id/board_name", "X1\n");
  put("/sys/class/dmi/id/bios_version", "Default string\n");
  sysinfo::Page p = sysinfo::page("dmi", g_root);
  CHECK_EQ(p.id, std::string("dmi"));
  CHECK_EQ(val(p, "Mainboard", "Manufacturer"), std::string("Board Maker"));
  CHECK_EQ(val(p, "Mainboard", "Product"), std::string("X1"));
  CHECK(!row(p, "BIOS", "Version"));
  CHECK(row(p, "More details", "Memory slots, caches") != nullptr);
  CHECK(!sysinfo::have_dmidecode_text());
  sysinfo::set_dmidecode_text(kDmidecode);
  CHECK(sysinfo::have_dmidecode_text());
  p = sysinfo::page("dmi", g_root);
  CHECK_EQ(val(p, "Memory", "Slots"), std::string("4"));
  CHECK(!row(p, "More details", "Memory slots, caches"));
  CHECK_EQ(val(p, "System", "Serial number"), std::string("<none>"));
  sysinfo::set_show_serials(true);
  p = sysinfo::page("dmi", g_root);
  CHECK_EQ(val(p, "System", "Serial number"), std::string("SN-12345"));
  sysinfo::set_show_serials(false);
  sysinfo::set_dmidecode_text("");
  std::string ids;
  for (auto &id : sysinfo::page_ids()) ids += id + " ";
  CHECK(ids.find("dmi") != std::string::npos);
  std::string cmd = "rm -rf '" + g_root + "'";
  CHECK_EQ(system(cmd.c_str()), 0);
}

int main() {
  test_parsers();
  test_pages();
  test_graphics_tools();
  test_dmidecode();
  return test_result("sysinfo");
}

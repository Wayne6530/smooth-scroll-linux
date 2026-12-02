// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "config.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdlib>
#include <fstream>
#include <string>

#include <unistd.h>

using namespace smooth_scroll;

int main(int argc, char* argv[])
{
  assert(argc == 4);

  DeviceCapabilities base_capabilities;
  base_capabilities.relative_axes[REL_X] = true;
  base_capabilities.relative_axes[REL_Y] = true;
  DeviceCapabilities wheel_capabilities;
  wheel_capabilities.relative_axes[REL_WHEEL] = true;
  assert(!base_capabilities.contains(wheel_capabilities));
  base_capabilities.merge(wheel_capabilities);
  assert(base_capabilities.contains(wheel_capabilities));
  assert(base_capabilities.isMouse());
  assert(isPointerButton(BTN_LEFT));
  assert(isPointerButton(BTN_TASK));
  assert(!isPointerButton(KEY_LEFTCTRL));
  assert(!isPointerButton(KEY_OK));

  Config config;
  assert(loadConfig(argv[1], config));
  assert(config.device_manager.debounce.count() == 750);
  auto filter = config.device_manager.filter;
  assert(filter.devices.size() == 3);
  const DeviceIds zero{ 0, 0 };
  assert(filter.excludes(zero, "Dell WMI hotkeys"));
  assert(!filter.excludes(zero, "Intel HID events"));
  assert(!filter.excludes(std::nullopt, "Dell WMI hotkeys"));
  assert(filter.excludes(std::nullopt, "PC Speaker"));
  DeviceInfo mouse;
  mouse.vendor_id = 0x046d;
  mouse.product_id = 0xc547;
  assert(filter.excludes(mouse));

  Config empty_config;
  assert(loadConfig(argv[2], empty_config));
  assert(!empty_config.device_manager.filter.excludes(mouse));
  assert(empty_config.session.profiles[0].smoother.auto_scroll_latch_on_release);
  assert(empty_config.session.profiles[0].smoother.auto_scroll_speed_exponent == 1.0);

  char temporary_path[] = "/tmp/smooth-scroll-config-XXXXXX";
  const int fd = mkstemp(temporary_path);
  assert(fd >= 0);
  close(fd);
  for (const char* exponent : { "0.5", "1.0", "2.0", "2.2", "3.0", "4.0", "1000.0" })
  {
    {
      std::ofstream file(temporary_path);
      file << "auto_scroll_latch_on_release = false\nauto_scroll_speed_exponent = " << exponent << "\n";
    }
    Config curve_config;
    const double value = std::stod(exponent);
    assert(loadConfig(temporary_path, curve_config));
    assert(!curve_config.session.profiles[0].smoother.auto_scroll_latch_on_release);
    assert(curve_config.session.profiles[0].smoother.auto_scroll_speed_exponent == value);
  }
  {
    std::ofstream file(temporary_path);
    file << "auto_scroll_latch_on_release = 123\nauto_scroll_speed_exponent = \"invalid\"\n";
  }
  Config fallback_config;
  assert(loadConfig(temporary_path, fallback_config));
  assert(fallback_config.session.profiles[0].smoother.auto_scroll_latch_on_release);
  assert(fallback_config.session.profiles[0].smoother.auto_scroll_speed_exponent == 1.0);
  assert(fallback_config.device_manager.direct_mode_toggle_key == KEY_SCROLLLOCK);
  const auto load_direct = [&](const char* options) {
    std::ofstream(temporary_path) << options;
    return loadConfig(temporary_path, fallback_config);
  };
  assert(load_direct("direct_mode_toggle_key=275"));
  assert(fallback_config.device_manager.direct_mode_toggle_key == 275);
  assert(load_direct("direct_mode_toggle_key=0"));
  assert(fallback_config.device_manager.direct_mode_toggle_key == 0);
  assert(load_direct("direct_mode_toggle_key=768"));
  assert(fallback_config.device_manager.direct_mode_toggle_key == KEY_SCROLLLOCK);
  const std::string allow = "device_filter_mode=1\ndevice_filter_rules=";
  for (const char* rules :
       { "[]", "[{}]", "[1]", "[{name=''}]", "[{name=true}]", "[{vendor_id=0}]", "[{vendor_id=0,product_id=0.0}]",
         "[{vendor_id=-1,product_id=0}]", "[{vendor_id=0,product_id=65536}]", "[{name='X',path='Y'}]" })
    assert(!load_direct((allow + rules).c_str()));
  assert(
      load_direct("ignored_devices=[{vendor_id=0,product_id=0}]\n"
                  "[device_filter]\nmode='allow'\ndevices=[{name='x'}]"));
  assert(fallback_config.device_manager.filter.devices.empty());
  assert(!fallback_config.device_manager.filter.excludes(zero, "Y"));
  assert(!load_direct("device_filter_mode=1"));
  assert(!load_direct("device_filter_rules=[{name='x'}]"));
  assert(!load_direct("device_filter_mode=2\ndevice_filter_rules=[]"));
  assert(!load_direct("device_filter_mode=0.0\ndevice_filter_rules=[]"));
  assert(!load_direct("device_filter_mode='deny'\ndevice_filter_rules=[{name='x'}]"));
  assert(!load_direct("device_filter_mode=1\ndevice_filter_mode=0\ndevice_filter_rules=[{name='x'}]"));
  assert(load_direct((allow + "[{name='X',vendor_id=0,product_id=0},{vendor_id=0,product_id=0}]").c_str()));
  assert(!fallback_config.device_manager.filter.excludes(zero, "Y"));
  assert(fallback_config.device_manager.filter.excludes(std::nullopt, "X"));
  assert(load_direct("device_filter_mode=0\ndevice_filter_rules=[]"));
  assert(!fallback_config.device_manager.filter.excludes(zero, "X"));
  assert(load_direct(""));
  assert(!fallback_config.device_manager.filter.excludes(std::nullopt, "X"));
  assert(unlink(temporary_path) == 0);
  Config missing_config;
  assert(loadConfig(temporary_path, missing_config));
  assert(missing_config.device_manager.filter.devices.empty());

  Config invalid_config;
  assert(!loadConfig(argv[3], invalid_config));

  return 0;
}

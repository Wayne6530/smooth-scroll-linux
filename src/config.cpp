// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "config.h"

#include <algorithm>
#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>

#include <fmt/ranges.h>
#include <spdlog/spdlog.h>
#include <toml++/toml.hpp>

namespace smooth_scroll
{
namespace
{

template <typename T>
void readOption(const toml::table& table, const char* name, T& value)
{
  if (auto option = table[name].value<T>())
  {
    value = *option;
    SPDLOG_INFO("Config loaded: {} = {}", name, value);
  }
  else if (table.contains(name))
  {
    SPDLOG_WARN("Config '{}' invalid, using default: {}", name, value);
  }
}

template <typename Enum>
void readEnum(const toml::table& table, const char* name, Enum& value, int minimum, int maximum)
{
  if (auto option = table[name].value<int>(); option && *option >= minimum && *option <= maximum)
  {
    value = static_cast<Enum>(*option);
    SPDLOG_INFO("Config loaded: {} = {}", name, *option);
  }
  else if (table.contains(name))
  {
    SPDLOG_WARN("Config '{}' invalid, using default: {}", name, static_cast<int>(value));
  }
}

bool readKeyList(const toml::table& table, const char* name, std::vector<unsigned int>& keys)
{
  if (const auto* array = table[name].as_array())
  {
    keys.clear();
    for (const auto& element : *array)
    {
      if (auto value = element.value<unsigned int>(); value && *value < KEY_CNT)
      {
        assert(!isPointerButton(*value));
        keys.push_back(*value);
      }
    }
  }
  std::sort(keys.begin(), keys.end());
  keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
  SPDLOG_INFO("Use {} {}", name, keys);
  return true;
}

bool readDeviceFilter(const toml::table& root, DeviceFilter& filter)
{
  if (!root.contains("device_filter_mode") && !root.contains("device_filter_rules"))
  {
    filter = DeviceFilter{};
    return true;
  }

  const auto mode = root["device_filter_mode"].value_exact<std::int64_t>();
  const auto* rules = root["device_filter_rules"].as_array();
  if ((mode != 0 && mode != 1) || !rules)
  {
    SPDLOG_ERROR("Set device_filter_mode to 0 (deny) or 1 (allow) and supply a device_filter_rules array");
    return false;
  }
  if (mode == 1 && rules->empty())
  {
    SPDLOG_ERROR("Allow mode requires at least one rule in device_filter_rules");
    return false;
  }

  DeviceFilter parsed;
  parsed.mode = static_cast<DeviceFilter::Mode>(*mode);
  for (const auto& element : *rules)
  {
    if (const auto* table = element.as_table())
    {
      DeviceRule rule;
      rule.name = (*table)["name"].value<std::string>();
      const auto vendor = (*table)["vendor_id"].value_exact<std::int64_t>();
      const auto product = (*table)["product_id"].value_exact<std::int64_t>();
      if (vendor && product && *vendor >= 0 && *vendor <= 0xffff && *product >= 0 && *product <= 0xffff)
        rule.ids = DeviceIds{ static_cast<unsigned>(*vendor), static_cast<unsigned>(*product) };

      const std::size_t matchedFields = (rule.name ? 1 : 0) + (rule.ids ? 2 : 0);
      if (matchedFields && matchedFields == table->size() && (!rule.name || !rule.name->empty()))
      {
        parsed.devices.push_back(std::move(rule));
        continue;
      }
    }
    SPDLOG_ERROR("Invalid device_filter_rules[{}]: use a nonempty name, a 16-bit vendor_id/product_id pair, or both",
                 parsed.devices.size());
    return false;
  }

  for (const auto& rule : parsed.devices)
    if (rule.ids && rule.name &&
        std::any_of(parsed.devices.begin(), parsed.devices.end(), [&](const DeviceRule& other) {
          return !other.name && other.ids && other.ids->vendor == rule.ids->vendor &&
                 other.ids->product == rule.ids->product;
        }))
      SPDLOG_WARN("Device filter rule for '{}' is covered by its model-only rule", *rule.name);

  filter = std::move(parsed);
  return true;
}

void readProfile(const toml::table& table, ProfileConfig& profile)
{
  readOption(table, "free_spin_button", profile.free_spin_button);
  readOption(table, "drag_view_button", profile.drag_view_button);
  readOption(table, "auto_scroll_button", profile.auto_scroll_button);
  readOption(table, "wheel_passthrough", profile.wheel_passthrough);
  readKeyList(table, "keyboard_braking_keys", profile.keyboard_braking_keys);
  readKeyList(table, "keyboard_passthrough_keys", profile.keyboard_passthrough_keys);
  assert(profile.auto_scroll_button == 0 || (profile.auto_scroll_button != profile.drag_view_button &&
                                             profile.auto_scroll_button != profile.free_spin_button));
  auto& options = profile.smoother;
  readEnum(table, "smooth_mode", options.smooth_mode, 0, 2);
  readOption(table, "wheel_tick_distance", options.wheel_tick_distance);
  readOption(table, "tick_interval_microseconds", options.tick_interval_microseconds);
  readOption(table, "min_deceleration", options.min_deceleration);
  readOption(table, "max_deceleration", options.max_deceleration);
  readOption(table, "initial_speed", options.initial_speed);
  readOption(table, "speed_factor", options.speed_factor);
  readOption(table, "speed_smooth_window_microseconds", options.speed_smooth_window_microseconds);
  readOption(table, "max_speed_change_lowerbound", options.max_speed_change_lowerbound);
  readOption(table, "min_speed_change_upperbound", options.min_speed_change_upperbound);
  readOption(table, "min_speed_change_ratio", options.min_speed_change_ratio);
  readOption(table, "max_speed_change_ratio", options.max_speed_change_ratio);
  readOption(table, "damping", options.damping);
  readOption(table, "use_reverse_scroll_braking", options.use_reverse_scroll_braking);
  readOption(table, "max_reverse_scroll_braking_microseconds", options.max_reverse_scroll_braking_microseconds);
  readOption(table, "max_reverse_scroll_braking_times", options.max_reverse_scroll_braking_times);
  readOption(table, "reverse_scroll_intent_window_microseconds", options.reverse_scroll_intent_window_microseconds);
  readOption(table, "use_mouse_movement_braking", options.use_mouse_movement_braking);
  readOption(table, "max_mouse_movement_distance", options.max_mouse_movement_distance);
  readOption(table, "mouse_movement_window_milliseconds", options.mouse_movement_window_milliseconds);
  readOption(table, "mouse_movement_delay_microseconds", options.mouse_movement_delay_microseconds);
  readEnum(table, "drag_view_activation_mode", options.drag_view_activation_mode, 0, 1);
  readOption(table, "drag_view_click_timeout_milliseconds", options.drag_view_click_timeout_milliseconds);
  readOption(table, "drag_view_speed", options.drag_view_speed);
  readEnum(table, "auto_scroll_activation_mode", options.auto_scroll_activation_mode, 0, 1);
  readEnum(table, "auto_scroll_axis_mode", options.auto_scroll_axis_mode, 0, 2);
  readEnum(table, "auto_scroll_wheel_action", options.auto_scroll_wheel_action, 0, 1);
  readEnum(table, "auto_scroll_exit_button_mode", options.auto_scroll_exit_button_mode, 0, 1);
  readOption(table, "auto_scroll_latch_on_release", options.auto_scroll_latch_on_release);
  readOption(table, "auto_scroll_speed_exponent", options.auto_scroll_speed_exponent);
  readOption(table, "auto_scroll_deadzone", options.auto_scroll_deadzone);
  readOption(table, "auto_scroll_click_timeout_milliseconds", options.auto_scroll_click_timeout_milliseconds);
  readOption(table, "auto_scroll_speed_factor", options.auto_scroll_speed_factor);
  readOption(table, "auto_scroll_max_speed", options.auto_scroll_max_speed);
}

}  // namespace

bool loadConfig(const std::string& path, Config& config)
{
  toml::table table;
  std::ifstream input(path, std::ios::binary);
  if (!input)
  {
    SPDLOG_INFO("Cannot open config file '{}': {}. Using defaults.", path, std::strerror(errno));
  }
  else
  {
    try
    {
      table = toml::parse(input, path);
    }
    catch (const toml::parse_error& error)
    {
      SPDLOG_ERROR("Cannot parse config file '{}' at line {}: {}", path, error.source().begin.line,
                   error.description());
      return false;
    }
  }

  if (auto value = table["device_event_debounce_milliseconds"].value<int>(); value && *value >= 0)
  {
    config.device_manager.debounce = std::chrono::milliseconds{ *value };
    SPDLOG_INFO("Config loaded: device_event_debounce_milliseconds = {}", *value);
  }
  else if (table.contains("device_event_debounce_milliseconds"))
  {
    SPDLOG_WARN("Config 'device_event_debounce_milliseconds' invalid, using default: {}",
                config.device_manager.debounce.count());
  }

  if (!readDeviceFilter(table, config.device_manager.filter))
    return false;

  config.device_manager.direct_mode_toggle_key = DeviceConfig{}.direct_mode_toggle_key;
  readEnum(table, "direct_mode_toggle_key", config.device_manager.direct_mode_toggle_key, 0, KEY_MAX);

  config.session.profiles.clear();
  config.session.profiles.emplace_back();
  readProfile(table, config.session.profiles.back());
  if (const auto* profiles = table["profiles"].as_array())
  {
    for (const auto& node : *profiles)
    {
      const auto* profile_table = node.as_table();
      assert(profile_table);
      ProfileConfig profile;
      readProfile(*profile_table, profile);
      config.session.profiles.push_back(std::move(profile));
    }
  }
#ifndef NDEBUG
  const int toggle_key = static_cast<int>(config.device_manager.direct_mode_toggle_key);
  if (toggle_key != 0)
  {
    for (const auto& profile : config.session.profiles)
    {
      assert(toggle_key != profile.free_spin_button && toggle_key != profile.drag_view_button &&
             toggle_key != profile.auto_scroll_button);
      assert(
          !std::binary_search(profile.keyboard_braking_keys.begin(), profile.keyboard_braking_keys.end(), toggle_key));
      assert(!std::binary_search(profile.keyboard_passthrough_keys.begin(), profile.keyboard_passthrough_keys.end(),
                                 toggle_key));
    }
  }
#endif
  return true;
}

}  // namespace smooth_scroll

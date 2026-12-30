#include "esphome/core/log.h"
#include "samsung_ac.h"
#include "util.h"
#include "conversions.h"
#include <vector>
#include <set>
#include <algorithm>
#include <cmath>

namespace esphome
{
  namespace samsung_ac
  {
    climate::ClimateTraits Samsung_AC_Climate::traits()
    {
      climate::ClimateTraits traits;

      traits.add_feature_flags(climate::CLIMATE_SUPPORTS_CURRENT_TEMPERATURE);
      if (device->supports_action())
        traits.add_feature_flags(climate::CLIMATE_SUPPORTS_ACTION);

      traits.set_visual_temperature_step(1);
      traits.set_visual_min_temperature(16);
      traits.set_visual_max_temperature(30);

      traits.set_supported_modes({climate::CLIMATE_MODE_OFF,
                                  this->get_map_auto_to_heat_cool() ? climate::CLIMATE_MODE_HEAT_COOL : climate::CLIMATE_MODE_AUTO,
                                  climate::CLIMATE_MODE_COOL,
                                  climate::CLIMATE_MODE_DRY,
                                  climate::CLIMATE_MODE_FAN_ONLY,
                                  climate::CLIMATE_MODE_HEAT});

      if (device->supports_fan_modes()) {
        // ESPHome lists standard fan modes in enum order, so "middle" ends up after
        // "high" in Home Assistant. fan_mode_medium exposes "medium" instead, which
        // sorts as auto, low, medium, high. Off by default to keep "middle" working.
        traits.set_supported_fan_modes({climate::CLIMATE_FAN_HIGH,
                                        device->fan_mode_medium() ? climate::CLIMATE_FAN_MEDIUM
                                                                  : climate::CLIMATE_FAN_MIDDLE,
                                        climate::CLIMATE_FAN_LOW,
                                        climate::CLIMATE_FAN_AUTO});
      }

      {
        auto supported = device->get_supported_alt_modes();
        if (!supported->empty())
        {
          for (const AltModeDesc &mode : *supported)
          {
            auto preset = altmodename_to_preset(mode.name);
            if (preset.has_value())
            {
              traits.add_supported_preset(preset.value());
            }
          }
        }
      }

      {
        bool h = device->supports_horizontal_swing();
        bool v = device->supports_vertical_swing();

        if (h || v)
        {
          traits.add_supported_swing_mode(climate::CLIMATE_SWING_OFF);
          if (h)
            traits.add_supported_swing_mode(climate::CLIMATE_SWING_HORIZONTAL);
          if (v)
            traits.add_supported_swing_mode(climate::CLIMATE_SWING_VERTICAL);
          if (h && v)
            traits.add_supported_swing_mode(climate::CLIMATE_SWING_BOTH);
        }
      }

      return traits;
    }

    void Samsung_AC_Climate::control(const climate::ClimateCall &call)
    {
      traits();

      ProtocolRequest request;

      auto targetTempOpt = call.get_target_temperature();
      if (targetTempOpt.has_value())
        request.target_temp = targetTempOpt.value();

      auto modeOpt = call.get_mode();
      const bool mode_changed = modeOpt.has_value();

      if (mode_changed)
      {
        if (modeOpt.value() == climate::ClimateMode::CLIMATE_MODE_OFF)
        {
          request.power = false;
        }
        else
        {
          if (this->get_map_auto_to_heat_cool() && modeOpt.value() == climate::ClimateMode::CLIMATE_MODE_HEAT_COOL)
          {
            request.mode = Mode::Auto;  // HA Heat/Cool -> Samsung Auto
          }
          else
          {
            request.mode = climatemode_to_mode(modeOpt.value());
          }
        }
      }

      auto fanmodeOpt = call.get_fan_mode();
      auto custom_fan = call.get_custom_fan_mode();
      
      if (fanmodeOpt.has_value())
      {
        request.fan_mode = climatefanmode_to_fanmode(fanmodeOpt.value());
      }
      else if (!custom_fan.empty()) 
      {
        request.fan_mode = customfanmode_to_fanmode(custom_fan.c_str());
      }
     
      else if (mode_changed)
      {
        FanMode auto_fan = climatefanmode_to_fanmode(climate::CLIMATE_FAN_AUTO);
        request.fan_mode = auto_fan;
      }
      auto presetOpt = call.get_preset();
      if (presetOpt.has_value())
      {
        set_alt_mode_by_name(request, preset_to_altmodename(presetOpt.value()));
      }
      auto custom_preset = call.get_custom_preset();
      if (!custom_preset.empty()) {
        set_alt_mode_by_name(request, AltModeName(custom_preset.c_str()));
      }
      
      auto swingModeOpt = call.get_swing_mode();
      if (swingModeOpt.has_value())
      {
        request.swing_mode = climateswingmode_to_swingmode(swingModeOpt.value());
      }

      device->publish_request(request);
    }

    void Samsung_AC_Climate::set_alt_mode_by_name(ProtocolRequest &request, const AltModeName &name)
    {
      auto supported = device->get_supported_alt_modes();
      auto mode = std::find_if(supported->begin(), supported->end(), [&name](const AltModeDesc &x)
                               { return x.name == name; });
      if (mode == supported->end())
      {
        ESP_LOGW(TAG, "Unsupported alt_mode %s", name.c_str());
        return;
      }
      if (device->is_sleep_wired_controller(mode->value))
      {
        // Setting 0x4048 makes the unit switch 0x4060 to Sleep and the wired controller show its icon
        request.sleep_wired_controller = true;
        device->set_wired_sleep_unconfirmed(true);
        return;
      }
      // Also when Sleep was just sent and not reported yet: 0x4060 = 0 alone does not clear the wired Sleep
      if (device->in_sleep_wired_controller())
      {
        request.sleep_wired_controller = false;
        device->set_wired_sleep_unconfirmed(false);
      }
      request.alt_mode = mode->value;
    }

    void Samsung_AC_Climate::apply_fanmode_from_device(FanMode value)
    {
      auto fanmode = fanmode_to_climatefanmode(value);
      if (fanmode.has_value())
      {
        if (*fanmode == climate::CLIMATE_FAN_MIDDLE && device->fan_mode_medium())
          fanmode = climate::CLIMATE_FAN_MEDIUM;
        this->set_fan_mode_(*fanmode);
        this->clear_custom_fan_mode_();
      }
      else
      {
        this->clear_custom_fan_mode_();

        std::string custom = fanmode_to_custom_climatefanmode(value);
        if (!custom.empty())
        {
          this->set_custom_fan_mode_(custom.c_str());
        }
      }
    }

    static bool same_float(float a, float b)
    {
      return (std::isnan(a) && std::isnan(b)) || a == b;
    }

    void Samsung_AC_Climate::publish_state_if_changed()
    {
      PublishedState now{this->mode,
                         this->action,
                         this->current_temperature,
                         this->target_temperature,
                         this->fan_mode,
                         std::string(this->get_custom_fan_mode().c_str()),
                         this->preset,
                         std::string(this->get_custom_preset().c_str()),
                         this->swing_mode};
      if (published_.has_value())
      {
        const auto &last = published_.value();
        if (last.mode == now.mode && last.action == now.action &&
            same_float(last.current_temperature, now.current_temperature) &&
            same_float(last.target_temperature, now.target_temperature) && last.fan_mode == now.fan_mode &&
            last.custom_fan_mode == now.custom_fan_mode && last.preset == now.preset &&
            last.custom_preset == now.custom_preset && last.swing_mode == now.swing_mode)
          return;
      }
      published_ = now;
      this->publish_state();
    }

    void Samsung_AC_Climate::apply_altmode_from_device(const AltModeDesc &mode)
    {
      auto preset = altmodename_to_preset(mode.name);
      if (preset.has_value())
      {
        this->set_preset_(*preset);
        this->clear_custom_preset_();
      }
      else
      {
        this->clear_custom_preset_();
        this->set_custom_preset_(mode.name.c_str());
      }
    }

  } // namespace samsung_ac
} // namespace esphome

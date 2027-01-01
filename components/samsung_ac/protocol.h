#pragma once

#include <set>
#include <functional>
#include <utility>
#include "esphome/core/optional.h"
#include "util.h"

namespace esphome
{
    namespace samsung_ac
    {
        extern bool non_nasa_keepalive;
        extern uint16_t non_nasa_tx_delay_ms;

        // Which message the power and energy of a Non-NASA outdoor unit are taken from
        enum class NonNasaPowerSource : uint8_t
        {
            Auto = 0, // the first of Cmd8D, CmdA5, CmdF3 that the unit currently sends
            Cmd8D = 1,
            CmdA5 = 2,
            CmdF3 = 3,
        };
        extern NonNasaPowerSource non_nasa_power_source;

        // How the power of a Non-NASA outdoor unit is divided over its indoor units (an estimate)
        enum class NonNasaPowerSplit : uint8_t
        {
            Off = 0,      // no split
            Capacity = 1, // by the capacity each indoor unit asks for (Cmd40)
            Valve = 2,    // by the opening of each unit's expansion valve (CmdF1)
            Heat = 3,     // by coil temperature against room temperature, times fan speed (Cmd2F, Cmd23)
        };
        extern NonNasaPowerSplit non_nasa_power_split;
        // Mains voltage for the power estimate from the CmdF3 current
        extern float non_nasa_mains_voltage;
        // Estimate the mains voltage from the DC link voltage of the inverter instead; the
        // configured value counts until a DC link voltage has been seen
        extern bool non_nasa_mains_voltage_auto;
        // Let the energy follow the unit's own counter (CmdC5) where the unit has one
        extern bool non_nasa_energy_counter;

        enum class DecodeResultType
        {
            Fill = 1,
            Discard = 2,
            Processed = 3
        };

        struct DecodeResult
        {
            DecodeResultType type;
            uint16_t bytes; // when Processed
        };

        enum class Mode
        {
            Unknown = -1,
            Auto = 0,
            Cool = 1,
            Dry = 2,
            Fan = 3,
            Heat = 4,
        };

        // What the unit is doing, reported as the climate hvac_action
        enum class Action
        {
            Off,
            Heating,
            Cooling,
            Drying,
            Fan,
            Idle,
            Defrosting,
        };

        enum class WaterHeaterMode
        {
            Unknown = -1,
            Eco = 0,
            Standard = 1,
            Power = 2,
            Force = 3,
        };

        enum class FanMode
        {
            Unknown = -1,
            Auto = 0,
            Low = 1,
            Mid = 2,
            High = 3,
            Turbo = 4,
            Off = 5
        };

        typedef std::string AltModeName;
        typedef uint8_t AltMode;

        // A preset that a unit reports without a protocol value of its own (Non-NASA units, Cmd23).
        // The device maps it to the value configured for that preset in YAML.
        enum class ReportedPreset : uint8_t
        {
            None = 0,
            Quiet = 1,
            Fast = 2,
            WindFree = 3,
        };

        struct AltModeDesc
        {
            AltModeName name;
            AltMode value;
        };

        enum class SwingMode : uint8_t
        {
            Fix = 0,
            Vertical = 1,
            Horizontal = 2,
            All = 3
        };

        struct NasaServiceValue;

        class MessageTarget
        {
        public:
            virtual uint32_t get_miliseconds() = 0;
            virtual void publish_data(uint8_t id, std::vector<uint8_t> &&data) = 0;
            // One transmission, with the deadline started only after actual UART delivery.
            virtual void publish_data_once(uint8_t id, std::vector<uint8_t> &&data, std::function<void()> on_sent)
            {
                publish_data(id, std::move(data));
                on_sent();
            }
            // Unsupported transports fail closed instead of bypassing the send-time guard.
            virtual bool publish_data_once_guarded(uint8_t id, std::vector<uint8_t> &&data,
                                                  std::function<bool()> can_send, std::function<void()> on_sent)
            {
                return false;
            }
            virtual bool is_bus_ready() { return false; }
            virtual void set_display_light(const std::string &address, optional<bool> value) {}
            virtual void ack_data(uint8_t id) = 0;
            virtual void register_address(const std::string address) = 0;
            virtual void set_power(const std::string address, bool value) = 0;
            virtual void set_automatic_cleaning(const std::string address, bool value) = 0;
            virtual void set_silence_mode(const std::string address, bool value) = 0;
            virtual void set_thermo_state(const std::string address, bool value) = 0;
            virtual void set_defrost_state(const std::string address, bool value) = 0;
            virtual void set_operation_mode_real(const std::string address, int value) = 0;
            virtual void set_water_heater_power(const std::string address, bool value) = 0;
            virtual void set_room_temperature(const std::string address, float value) = 0;
            virtual void set_target_temperature(const std::string address, float value) = 0;
            virtual void set_water_outlet_target(const std::string address, float value) = 0;
            virtual void set_outdoor_temperature(const std::string address, float value) = 0;
            virtual void set_indoor_eva_in_temperature(const std::string address, float value) = 0;
            virtual void set_indoor_eva_out_temperature(const std::string address, float value) = 0;
            virtual void set_target_water_temperature(const std::string address, float value) = 0;
            virtual void set_mode(const std::string address, Mode mode) = 0;
            virtual void set_water_heater_mode(const std::string address, WaterHeaterMode waterheatermode) = 0;
            virtual void set_fanmode(const std::string address, FanMode fanmode) = 0;
            virtual void set_altmode(const std::string address, AltMode altmode) = 0;
            virtual void set_reported_preset(const std::string address, ReportedPreset preset) = 0;
            virtual void set_swing_vertical(const std::string address, bool vertical) = 0;
            virtual void set_swing_horizontal(const std::string address, bool horizontal) = 0;
            virtual void set_custom_sensor(const std::string address, uint16_t message_number, float value) = 0;
            virtual bool has_nasa_service_telemetry() const { return false; }
            virtual bool wants_nasa_service_telemetry(const std::string &address, uint16_t code) { return false; }
            virtual void set_nasa_service_telemetry(const std::string &address, uint16_t code, const NasaServiceValue &value) {}
            virtual void set_error_code(const std::string address, int error_code) = 0;
            virtual void set_outdoor_instantaneous_power(const std::string &address, float value) = 0;
            virtual void set_outdoor_cumulative_energy(const std::string &address, float value) = 0;
            virtual void set_outdoor_current(const std::string &address, float value) = 0;
            virtual void set_outdoor_voltage(const std::string &address, float value) = 0;
            virtual void set_outdoor_operation_odu_mode_text_sensor(const std::string &address, int value) = 0;
            virtual void set_outdoor_operation_heatcool_text_sensor(const std::string &address, int value) = 0;
        };

        struct ProtocolRequest
        {
        public:
            optional<bool> power;
            optional<bool> automatic_cleaning;
            optional<bool> display_light;
            optional<bool> silence_mode;
            optional<bool> filter_reset;
            optional<bool> water_heater_power;
            optional<Mode> mode;
            optional<WaterHeaterMode> waterheatermode;
            optional<float> target_temp;
            optional<float> water_outlet_target;
            optional<float> target_water_temp;
            optional<FanMode> fan_mode;
            optional<SwingMode> swing_mode;
            optional<AltMode> alt_mode;
            optional<bool> sleep_wired_controller;
        };

        class Protocol
        {
        public:
            virtual void publish_request(MessageTarget *target, const std::string &address, ProtocolRequest &request) = 0;
            virtual void protocol_update(MessageTarget *target) = 0;
            virtual void enable_display_light(const std::string &address) {}
            virtual void refresh_display_light(const std::string &address) {}
        };

        enum class ProtocolProcessing
        {
            Auto = 0,
            NASA = 1,
            NonNASA = 2
        };

        extern ProtocolProcessing protocol_processing;

        DecodeResult process_data(std::vector<uint8_t> &data, MessageTarget *target);

        Protocol *get_protocol(const std::string &address);

        bool is_nasa_address(const std::string &address);

        // thermo: 0x4028, defrost: 0x402E, mode_real: 0x4002 (11 auto cool, 12 auto dry, 13 auto fan, 14 auto heat)
        Action calc_action(bool power, Mode mode, optional<bool> thermo, optional<bool> defrost,
                           optional<int> mode_real, bool defrosting_action);

        enum class AddressType
        {
            Outdoor = 0,
            Indoor = 1,
            Other = 2
        };

        AddressType get_address_type(const std::string &address);

    } // namespace samsung_ac
} // namespace esphome

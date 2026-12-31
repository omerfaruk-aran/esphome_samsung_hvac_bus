#pragma once

#include <cmath>
#include <list>
#include <vector>
#include <map>
#include <optional>
#include "protocol.h"
#include "util.h"

namespace esphome
{
    namespace samsung_ac
    {
        enum class NonNasaFanspeed : uint8_t
        {
            Auto = 0,
            Low = 2,
            Medium = 4,
            High = 5,
            Fresh = 6,
            Turbo = 7
        };

        enum class NonNasaMode : uint8_t
        {
            Heat = 0x01,
            Cool = 0x02,
            Dry = 0x04,
            Fan = 0x08,
            Auto_Heat = 0x21,
            Auto = 0x22
        };

        enum class NonNasaWindDirection : uint8_t
        {
            Vertical = 26,
            Horizontal = 27,
            FourWay = 28,
            Stop = 31
        };

        enum class TemperatureUnit : uint8_t
        {
            Celsius,
            Fahrenheit
        };

        struct Temperature
        {
            TemperatureUnit unit;
            uint8_t temperature;

            static Temperature decode(uint8_t data);
            uint8_t encode();
            std::string to_string();
            float to_celsius();
            void set_from_celsius(float celsius);
        };

        struct NonNasaCommand20 // from indoor units
        {
            Temperature target_temp = { TemperatureUnit::Celsius, 0 };
            Temperature room_temp = { TemperatureUnit::Celsius, 0 };
            Temperature pipe_in = { TemperatureUnit::Celsius, 0 };
            Temperature pipe_out = { TemperatureUnit::Celsius, 0 };

            NonNasaFanspeed fanspeed = NonNasaFanspeed::Auto;
            NonNasaMode mode = NonNasaMode::Heat;
            NonNasaWindDirection wind_direction = NonNasaWindDirection::Stop;

            bool power = false;
            bool filter_warning = false; // the unit asks for its filter to be cleaned
            bool defrost = false;        // the unit reports a defrost (byte 8 bit 0x10)
            bool thermo_on = false;      // the unit asks the compressor to run for it (byte 9 bits 0x0c)
            uint8_t error_mask = 0;      // faults of the indoor unit, one bit each (byte 10)

            std::string to_string();
        };

        struct NonNasaCommand2F // from indoor unit
        {
            float room_temp = 0; // degrees Celsius, resolution 0.1
            float pipe_in = 0;
            float pipe_out = 0;

            std::string to_string();
        };

        struct NonNasaCommand23 // from indoor unit
        {
            uint16_t fan_rpm = 0;  // fan speed of the indoor unit
            bool windfree = false; // WindFree is active
            bool quiet = false;    // Quiet (the Comfort option of the remote sets it too)
            bool fast = false;     // Fast

            std::string to_string();
        };

        struct NonNasaCommandC0 // from outdoor unit
        {
            uint8_t outdoor_unit_operation_mode = 0;
            bool outdoor_unit_4_way_valve = false;
            bool outdoor_unit_hot_gas_bypass = false;
            bool outdoor_unit_compressor = false;
            bool outdoor_unit_ac_fan = false;
            Temperature outdoor_unit_outdoor_temp = { TemperatureUnit::Celsius, 0 };
            Temperature outdoor_unit_discharge_temp = { TemperatureUnit::Celsius, 0 };
            Temperature outdoor_unit_condenser_mid_temp = { TemperatureUnit::Celsius, 0 };

            std::string to_string();
        };

        struct NonNasaCommandC1 // from outdoor unit
        {
            Temperature outdoor_unit_sump_temp = { TemperatureUnit::Celsius, 0 };

            std::string to_string();
        };

        struct NonNasaCommandC6
        {
            bool control_status = false;
            std::string to_string()
            {
                return "control_status:" + std::to_string(control_status);
            };
        };

        struct NonNasaCommandF0 // from outdoor unit
        {
            bool outdoor_unit_freeze_protection = false;
            bool outdoor_unit_heating_overload = false;
            bool outdoor_unit_defrost_control = false;
            bool outdoor_unit_discharge_protection = false;
            bool outdoor_unit_current_control = false;
            uint8_t inverter_order_frequency_hz = 0;
            uint8_t inverter_target_frequency_hz = 0;
            uint8_t inverter_current_frequency_hz = 0;
            bool outdoor_unit_bldc_fan = false;
            uint16_t outdoor_unit_fan_rpm = 0;        // byte 8 times 10
            bool outdoor_unit_four_way_valve = false; // byte 9 bit 0x40
            uint16_t outdoor_unit_error_code = 0;

            std::string to_string();
        };

        struct NonNasaCommand8D // from outdoor unit
        {
            float inverter_current_a = 0;
            float inverter_voltage_v = 0;
            float inverter_power_w = 0;
            // False when the message holds the state of the indoor unit instead (seen on single splits)
            bool holds_power = true;

            std::string to_string();
        };

        struct NonNasaCommandA5 // from outdoor unit
        {
            uint16_t input_power_w = 0;

            std::string to_string();
        };

        struct NonNasaCommandC5 // from outdoor unit
        {
            // Energy the unit has used since it was switched on, in steps of 0.1 kWh
            uint8_t energy_steps = 0;

            std::string to_string();
        };

        struct NonNasaCommandF1 // from outdoor unit
        {
            uint16_t outdoor_unit_EEV_A = 0;
            uint16_t outdoor_unit_EEV_B = 0;
            uint16_t outdoor_unit_EEV_C = 0;
            uint16_t outdoor_unit_EEV_D = 0;

            std::string to_string();
        };

        struct NonNasaCommandF3 // from outdoor unit
        {
            uint8_t inverter_max_frequency_hz = 0;
            float inverter_total_capacity_requirement_kw = 0;
            uint8_t operating_state = 0; // byte 6, low 5 bits: see NonNASA-Protocol-Notes.md
            float inverter_current_a = 0;
            float inverter_voltage_v = 0;
            float inverter_power_w = 0;

            std::string to_string();
        };

        struct NonNasaCommandRaw
        {
            uint8_t length;
            uint8_t data[16 - 4 - 1];

            std::string to_string()
            {
                std::vector<uint8_t> vec(std::begin(data), std::begin(data) + length);
                return bytes_to_hex(vec);
            };
        };

        enum class NonNasaCommand : uint8_t
        {
            Cmd16 = 0x16, // board cc of a multi split: gas pipe temperatures of the ports
            Cmd17 = 0x17, // board cc: liquid pipe temperatures of ports B to D
            Cmd18 = 0x18, // board cc: liquid pipe temperature of port A
            Cmd1C = 0x1c, // indoor unit: paged data (filter run time, error history)
            Cmd20 = 0x20,
            Cmd23 = 0x23,
            Cmd24 = 0x24, // indoor unit: relative humidity
            Cmd2F = 0x2f,
            Cmd40 = 0x40, // indoor unit: capacity request
            Cmd54 = 0x54,
            Cmd8D = 0x8d,
            CmdA5 = 0xa5,
            CmdC0 = 0xc0,
            CmdC1 = 0xc1,
            CmdC5 = 0xc5,
            CmdC6 = 0xc6,
            CmdF0 = 0xf0,
            CmdF1 = 0xf1,
            CmdF3 = 0xf3,
            CmdF4 = 0xf4, // outdoor unit of a single split: DC link voltage
            CmdF8 = 0xF8,
        };

        struct NonNasaDataPacket
        {
            std::string src;
            std::string dst;

            NonNasaCommand cmd;

            NonNasaDataPacket()
            {
            }

            union
            {
                NonNasaCommand20 command20;
                NonNasaCommand23 command23;
                NonNasaCommand2F command2F;
                NonNasaCommandRaw command54; // Control message ack
                NonNasaCommand8D command8D;
                NonNasaCommandA5 commandA5;
                NonNasaCommandC0 commandC0;
                NonNasaCommandC1 commandC1;
                NonNasaCommandC5 commandC5;
                NonNasaCommandC6 commandC6;
                NonNasaCommandF0 commandF0;
                NonNasaCommandF1 commandF1;
                NonNasaCommandF3 commandF3;
                NonNasaCommandRaw commandF8; // Unknown structure for now
                NonNasaCommandRaw commandRaw;
            };

            DecodeResult decode(std::vector<uint8_t> &data);
            std::string to_string();
        };

        struct NonNasaRequest
        {
            std::string dst;

            Temperature target_temp = { TemperatureUnit::Celsius, 0 };
            Temperature room_temp = { TemperatureUnit::Celsius, 0 };
            NonNasaFanspeed fanspeed = NonNasaFanspeed::Auto;
            NonNasaMode mode = NonNasaMode::Heat;
            bool power = false;
            NonNasaWindDirection wind_direction = NonNasaWindDirection::Stop;
            // Ask the indoor unit to clear its filter counter and filter warning. The state fields
            // above are sent unchanged with it.
            bool filter_reset = false;

            std::vector<uint8_t> encode();
            std::string to_string();

            static NonNasaRequest create(std::string dst_address);
        };

        struct NonNasaRequestQueueItem
        {
            NonNasaRequest request;
            uint32_t time;
            uint32_t time_sent;
            uint8_t retry_count;
            uint8_t resend_count;
            // A filter reset on its own changes nothing else: while it waits for its Cmd54 it keeps
            // carrying the state the unit reports, so that a resend cannot undo a change made with
            // the remote in the meantime.
            bool state_from_unit = false;
        };

        extern std::list<NonNasaRequestQueueItem> nonnasa_requests;
        extern bool controller_registered;
        extern bool indoor_unit_awake;

        NonNasaWindDirection swingmode_to_wind_direction(SwingMode swing);
        uint8_t encode_request_wind_direction(NonNasaWindDirection wind_dir);

        DecodeResult try_decode_non_nasa_packet(std::vector<uint8_t> &data);
        void process_non_nasa_packet(MessageTarget *target);

        // What a unit says about itself: an indoor unit in Cmd28 and Cmd21, an outdoor unit in CmdF8.
        // It is written to the log when it is first seen and when it changes; nothing is published.
        struct NonNasaIdentification
        {
            std::string option_codes[3];  // [0] is the product option code; empty: not seen or never written
            float rated_cooling_kw = NAN; // rated capacity in cooling
            float rated_heating_kw = NAN; // rated capacity in heating
            // Software of the unit as the service software reads it: database code and date, such as
            // "2080A of 2019-03-14". Indoor units: Cmd21 sub-page 0. Outdoor units: CmdF8 page 1 (main
            // processor) and page 2 (inverter processor). Empty: not seen, or not a date.
            std::string software;
            std::string inverter_software;
        };

        // An option code as Samsung prints it (011C05-17EA29-271920-3715D4) from the two halves of five
        // bytes that Cmd28 carries. Empty when the code was never written (all ff).
        std::string non_nasa_option_code(const uint8_t *first_half, const uint8_t *second_half);

        // What the units told about themselves so far, one line per unit, for the configuration
        // report: the lines written when the values first arrive are soon out of the log.
        std::vector<std::string> non_nasa_identification_report();

        // Options that are off although the bus shows that this system has what they need, one line
        // each with the line of YAML that turns the option on. Written to the log with the list of
        // discovered devices, so that a user who never read the documentation learns of them.
        std::vector<std::string> non_nasa_suggestions();

        // The identification read from the unit at this address so far, or nullptr.
        const NonNasaIdentification *non_nasa_identification(const std::string &address);

        class NonNasaProtocol : public Protocol
        {
        public:
            NonNasaProtocol() = default;

            void publish_request(MessageTarget *target, const std::string &address, ProtocolRequest &request) override;
            void protocol_update(MessageTarget *target) override;

        protected:
            std::map<std::string, ProtocolRequest> outgoing_queue_; // std::string address -> ProtocolRequest
        };
    } // namespace samsung_ac
} // namespace esphome

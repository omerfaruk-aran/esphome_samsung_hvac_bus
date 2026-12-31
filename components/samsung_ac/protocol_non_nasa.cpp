#include <queue>
#include <algorithm>
#include <array>
#include <map>
#include <cmath>
#include <string>
#include <inttypes.h>
#include "esphome/core/hal.h"
#include "util.h"
#include "log.h"
#include "protocol_non_nasa.h"

std::map<std::string, esphome::samsung_ac::NonNasaCommand20> last_command20s_;

esphome::samsung_ac::NonNasaDataPacket nonpacket_;

namespace esphome
{
    namespace samsung_ac
    {
        static bool pending_keepalive_ = false;
        static uint32_t pending_keepalive_due_ms_ = 0;
        static uint32_t last_keepalive_sent_ms_ = 0;
        constexpr uint32_t KEEPALIVE_DELAY_MS = 30;
        constexpr uint32_t KEEPALIVE_MIN_INTERVAL_MS = 5000;

        // Non-NASA control TX scheduling (turnaround delay)
        static bool pending_control_tx_ = false;
        static uint32_t pending_control_tx_due_ms_ = 0;

        void send_register_controller(MessageTarget *target);

        // Registration rate-limiting: shared by initial registration and the wake-up path.
        // Both paths must respect the same 10-second minimum interval to avoid spamming
        // the RS-485 bus with D1 registration packets, which overwhelms the outdoor unit
        // and forces it to require a hard power-cycle reset.
        static uint32_t last_reg_attempt_ms_ = 0;
        constexpr uint32_t REG_MIN_INTERVAL_MS = 10000;

        // Rate-limited wrapper around send_register_controller().
        // Returns true if a packet was actually sent, false if still within the quiet period.
        // last_reg_attempt_ms_ == 0 means "never sent"; the first attempt is always allowed
        // through immediately. Subsequent attempts are rate-limited to REG_MIN_INTERVAL_MS.
        static bool try_send_register_controller(MessageTarget *target)
        {
            const uint32_t now = millis();
            if (last_reg_attempt_ms_ != 0 &&
                now - last_reg_attempt_ms_ < REG_MIN_INTERVAL_MS)
                return false;
            last_reg_attempt_ms_ = now;
            send_register_controller(target);
            return true;
        }

        // Track cumulative energy calculation per device address
        // Note: Energy tracker persists across device reconnections. This is intentional to maintain
        // cumulative energy across device restarts. The tracker is keyed by device address, so if
        // a device is removed and re-added with the same address, energy continues accumulating.
        // Note: Uses double for accumulated_energy_kwh to maintain precision during long-term accumulation,
        // matching NASA protocol approach. Converted to float only when publishing (API requirement).
        struct CumulativeEnergyTracker
        {
            double accumulated_energy_kwh = 0.0; // Accumulated energy in kWh (double for precision)
            uint32_t last_update_time_ms = 0;    // Last time power was updated (milliseconds)
            float last_power_w = 0.0f;           // Last power value in Watts
            bool has_previous_update = false;    // Track if we've had at least one update (handles millis()=0 edge case)
        };

        std::map<std::string, CumulativeEnergyTracker> cumulative_energy_trackers_;

        // When each indoor unit last sent a valid room, pipe in and pipe out temperature in Cmd2F.
        // While such a value is fresh it is the one published (0.1 degree) and Cmd20 (whole degrees)
        // leaves it alone, so the values don't jump between both. A value that Cmd2F has not renewed
        // for CMD2F_TIMEOUT_MS comes from Cmd20 again. The units seen so far send Cmd2F every 14 s.
        struct Cmd2FSeen
        {
            uint32_t at[3] = {0, 0, 0};
            bool seen[3] = {false, false, false};
        };
        enum Cmd2FValue
        {
            CMD2F_ROOM = 0,
            CMD2F_PIPE_IN = 1,
            CMD2F_PIPE_OUT = 2
        };
        const uint32_t CMD2F_TIMEOUT_MS = 60000;
        // Outside this range a Cmd2F value is not a temperature (fe0c, -50.0, marks a missing sensor
        // in other messages of this protocol) and is not published.
        const float CMD2F_MIN_TEMP = -40.0f;
        const float CMD2F_MAX_TEMP = 100.0f;
        std::map<std::string, Cmd2FSeen> cmd2f_seen_;

        static bool cmd2f_valid(float temp)
        {
            return temp >= CMD2F_MIN_TEMP && temp <= CMD2F_MAX_TEMP;
        }

        // True while Cmd2F of this unit keeps that value up to date (unsigned difference: safe across
        // the millis() wraparound)
        static bool cmd2f_fresh(const std::string &address, Cmd2FValue value, uint32_t now)
        {
            auto it = cmd2f_seen_.find(address);
            return it != cmd2f_seen_.end() && it->second.seen[value] &&
                   (uint32_t)(now - it->second.at[value]) < CMD2F_TIMEOUT_MS;
        }

        // Preset of each indoor unit as last reported in Cmd23, and when. Cmd20 repeats it, so that a
        // preset selected in Home Assistant (which cannot be set over the bus) is replaced by the real
        // one again. A report older than CMD23_TIMEOUT_MS no longer counts: the unit then shows no
        // preset. The units seen so far send Cmd23 every 14 s.
        struct ReportedPresetSeen
        {
            ReportedPreset preset = ReportedPreset::None;
            uint32_t at = 0;
        };
        const uint32_t CMD23_TIMEOUT_MS = 60000;
        std::map<std::string, ReportedPresetSeen> last_reported_presets_;

        // When each outdoor unit last sent each power message. Some units send Cmd8D with the power,
        // others (seen on an AJ080RCJ4EG multi-split) never send it and report CmdA5 and CmdF3
        // instead. Power and energy are published from one source per unit at a time, so that the
        // energy is not counted twice. With non_nasa_power_source: auto that is the first of Cmd8D,
        // CmdA5 and CmdF3 that arrived within POWER_SOURCE_TIMEOUT_MS; the timeout is three times
        // the slowest interval seen (CmdA5 is renewed once a minute). Units exist whose Cmd8D holds
        // other data than power; auto leaves such a Cmd8D out (see the decoding of Cmd8D).
        struct PowerSources
        {
            uint32_t at[4] = {0, 0, 0, 0}; // indexed by NonNasaPowerSource
            bool seen[4] = {false, false, false, false};
        };
        const uint32_t POWER_SOURCE_TIMEOUT_MS = 180000;

        std::map<std::string, PowerSources> power_sources_;

        // Outdoor units whose CmdF3 leaves the DC link voltage 0 (single splits seen so far). They
        // send it in CmdF4 instead, which is used for the voltage sensor only for these units.
        std::map<std::string, bool> voltage_from_cmdf4_;
        // A DC link under mains voltage is 300 V or more. Some single splits put a small number in
        // the voltage byte of CmdF3 that is no voltage: on an RC071DHXEA it is 0 in standby and 1
        // from the start of the compressor until the inverter is switched off again, a flag and
        // not a reading. Anything below this is taken as "not reported".
        const float CMDF3_MIN_VOLTAGE_V = 100.0f;

        // Experimental 230 V mains estimate from DC link readings (two tested systems).
        // Average valid readings over five minutes. Never use a stale/implausible estimate
        // for power; a missing measurement falls back to the configured fixed voltage.
        struct MainsEstimate
        {
            float voltage_v = 0; // 0 until the first valid reading
            float current_a = 0; // last CmdF3 current, tells whether the compressor runs
            uint32_t at = 0;
            uint32_t current_at = 0;
            bool current_seen = false;
        };
        const float DC_LINK_PER_MAINS_STOPPED = 1.35f;
        const float DC_LINK_PER_MAINS_RUNNING = 1.30f;
        const float DC_LINK_RUNNING_FROM_A = 0.5f;
        const float DC_LINK_MIN_V = 200.0f;
        const float DC_LINK_MAX_V = 420.0f;
        const float AUTO_MAINS_MIN_V = 180.0f;
        const float AUTO_MAINS_MAX_V = 280.0f;
        const uint32_t MAINS_AVERAGE_MS = 300000;
        std::map<std::string, MainsEstimate> mains_estimates_;

        // What the DC link said last about the mains, noted also while the option is off, only to
        // suggest the option (non_nasa_suggestions). Not used for any published value.
        std::map<std::string, MainsEstimate> mains_seen_;

        static void note_dc_link(const std::string &address, float dc_link_v, uint32_t now)
        {
            if (dc_link_v < DC_LINK_MIN_V || dc_link_v > DC_LINK_MAX_V)
                return;
            const auto it = mains_seen_.find(address);
            if (it == mains_seen_.end() || !it->second.current_seen ||
                (uint32_t)(now - it->second.current_at) >= MAINS_AVERAGE_MS)
                return;
            MainsEstimate &seen = it->second;
            const float mains = dc_link_v / (seen.current_a >= DC_LINK_RUNNING_FROM_A ? DC_LINK_PER_MAINS_RUNNING
                                                                                     : DC_LINK_PER_MAINS_STOPPED);
            if (mains >= AUTO_MAINS_MIN_V && mains <= AUTO_MAINS_MAX_V)
            {
                seen.voltage_v = mains;
                seen.at = now;
            }
        }

        static bool mains_estimate_fresh(const MainsEstimate &estimate, uint32_t now)
        {
            return estimate.voltage_v > 0 && (uint32_t)(now - estimate.at) < MAINS_AVERAGE_MS;
        }

        static void dc_link_reading(const std::string &address, float dc_link_v, uint32_t now)
        {
            if (!non_nasa_mains_voltage_auto || dc_link_v < DC_LINK_MIN_V || dc_link_v > DC_LINK_MAX_V)
                return;
            auto it = mains_estimates_.find(address);
            if (it == mains_estimates_.end() || !it->second.current_seen ||
                (uint32_t)(now - it->second.current_at) >= MAINS_AVERAGE_MS)
                return; // CmdF4 cannot infer the compressor state from stale CmdF3 current
            MainsEstimate &estimate = it->second;
            const float mains = dc_link_v / (estimate.current_a >= DC_LINK_RUNNING_FROM_A ? DC_LINK_PER_MAINS_RUNNING
                                                                                         : DC_LINK_PER_MAINS_STOPPED);
            if (mains < AUTO_MAINS_MIN_V || mains > AUTO_MAINS_MAX_V)
                return;
            if (!mains_estimate_fresh(estimate, now))
                estimate.voltage_v = mains;
            else
            {
                const float share = (float)(uint32_t)(now - estimate.at) / MAINS_AVERAGE_MS;
                estimate.voltage_v += (mains - estimate.voltage_v) * share;
            }
            estimate.at = now;
        }

        static float mains_voltage(const std::string &address, uint32_t now)
        {
            if (non_nasa_mains_voltage_auto)
            {
                auto it = mains_estimates_.find(address);
                if (it != mains_estimates_.end() && mains_estimate_fresh(it->second, now))
                    return it->second.voltage_v;
            }
            return non_nasa_mains_voltage;
        }

        // Readings below are inferred from logs of an AJ080RCJ4EG multi split with four
        // AR09RXWXCWKNEU indoor units and of an AR12RXWXCWKNEU single split. They are published as
        // custom sensors under the number (command << 8) | byte, like the CmdF0 readings; paged
        // Cmd1C adds the page: 0x1C00 | page << 4 | byte. docs_src/wiki/NonNASA-Protocol-Notes.md
        // lists them.
        static uint16_t raw_word(const NonNasaCommandRaw &raw, uint8_t byte)
        {
            return ((uint16_t)raw.data[byte - 4] << 8) | raw.data[byte - 3]; // raw.data starts at byte 4
        }

        // A stored error code holds one decimal digit in every four bits: 0x0554 is E554
        static float error_history_code(uint16_t word)
        {
            return (float)(((word >> 12) & 0xF) * 1000 + ((word >> 8) & 0xF) * 100 + ((word >> 4) & 0xF) * 10 + (word & 0xF));
        }

        // Pipe temperature of a port in 0.1 degrees; a port without a sensor sends 0xFE0C
        static void publish_port_temperature(MessageTarget *target, const std::string &address, uint16_t number, uint16_t word)
        {
            if (word != 0xFE0C)
                target->set_custom_sensor(address, number, (float)(int16_t)word / 10);
        }

        // Notes that the unit sent this power message, and tells whether it is the one to publish
        // power and energy from now (unsigned differences: safe across the millis() wraparound)
        static bool power_source_fresh(const PowerSources &sources, uint8_t index, uint32_t now)
        {
            return sources.seen[index] && (uint32_t)(now - sources.at[index]) < POWER_SOURCE_TIMEOUT_MS;
        }

        // Use the same source selection for publishing and read-only suggestions. This never
        // refreshes a timestamp or changes the selected source merely by opening a log connection.
        static bool power_source_selected(const PowerSources &sources, NonNasaPowerSource source, uint32_t now)
        {
            const uint8_t index = static_cast<uint8_t>(source);
            if (!power_source_fresh(sources, index, now))
                return false;
            if (non_nasa_power_source != NonNasaPowerSource::Auto)
                return source == non_nasa_power_source;
            for (uint8_t i = static_cast<uint8_t>(NonNasaPowerSource::Cmd8D); i < index; i++)
            {
                if (power_source_fresh(sources, i, now))
                    return false;
            }
            return true;
        }

        static bool power_source_active(const std::string &address, NonNasaPowerSource source, uint32_t now)
        {
            PowerSources &sources = power_sources_[address];
            const uint8_t index = static_cast<uint8_t>(source);
            sources.at[index] = now;
            sources.seen[index] = true;
            return power_source_selected(sources, source, now);
        }

        // Share of current times mains voltage that is real power, for the estimate from CmdF3.
        // Measured on an AJ080RCJ4EG multi split and on an AR12RXWXCWKX single split against a
        // sub-meter and the units' own figures, and by another user on a third unit: about 0.72 up
        // to 2.2 A (eleven hours at that current), 0.80 at 2.3 A, 1.0 from 3.0 A (within 3 % up to
        // 11.4 A). At low load these units do not correct their power factor. Between 2.3 and
        // 3.0 A nothing steady was measured; the straight line from 2.2 to 2.8 A fits the points
        // on both sides.
        const float F3_LOW_LOAD_POWER_FACTOR = 0.72f;
        const float F3_LOW_LOAD_BELOW_A = 2.2f;
        const float F3_FULL_POWER_FACTOR_FROM_A = 2.8f;

        static float f3_power_factor(float current_a)
        {
            if (current_a <= F3_LOW_LOAD_BELOW_A)
                return F3_LOW_LOAD_POWER_FACTOR;
            if (current_a >= F3_FULL_POWER_FACTOR_FROM_A)
                return 1.0f;
            return F3_LOW_LOAD_POWER_FACTOR + (1.0f - F3_LOW_LOAD_POWER_FACTOR) * (current_a - F3_LOW_LOAD_BELOW_A) /
                                                  (F3_FULL_POWER_FACTOR_FROM_A - F3_LOW_LOAD_BELOW_A);
        }

        static bool update_cumulative_energy_tracker(CumulativeEnergyTracker &tracker, float current_power_w, uint32_t now);

        // The published energy of a unit that counts its own energy (CmdC5, steps of 0.1 kWh).
        // For such a unit the integrated power is an estimate from the CmdF3 current, which was
        // seen to run 15 % above the unit's counter at low load. The two are joined: between two
        // steps of the counter the published energy follows the integrated power, but no further
        // than one step, and at each step it is set to what the counter says. So the total is the
        // counter's and the integrated power only fills in between its steps.
        // The counter is used once it has been seen to rise, so a unit whose CmdC5 stays zero keeps
        // the integrated power alone, as before. The counter starts again at 0 when the unit is
        // switched off: a fall is not counted. If CmdC5 stops, the integrated power takes over.
        struct EnergyCounter
        {
            double published_kwh = 0.0;       // what the energy sensor shows
            double last_integrated_kwh = 0.0; // integrated power at the previous update
            double since_step_kwh = 0.0;      // published since the counter's last step
            int last_steps = -1;              // the counter as last seen, -1 = not seen
            uint32_t last_seen_ms = 0;
            bool following = false;           // the published energy follows the counter
            bool hinted = false;              // the log has said that this unit has a counter
        };
        const double ENERGY_COUNTER_STEP_KWH = 0.1;
        // CmdC5 comes every 12 s; more than this between two of them is not a count of energy
        const int ENERGY_COUNTER_MAX_STEPS = 3;
        const uint32_t ENERGY_COUNTER_TIMEOUT_MS = 180000;

        std::map<std::string, EnergyCounter> energy_counters_;

        // Power per indoor unit of a multi split (non_nasa_power_split). No message carries the
        // consumption of one indoor unit, so the power of the outdoor unit is divided over the
        // indoor units that are switched on, by a weight that can be chosen:
        //   capacity  what the unit asks of the outdoor unit: Cmd40 byte 9 times 16/16, 11/16 or
        //             9/16 by the level in byte 11, the way the outdoor unit adds them up in CmdF3
        //   valve     steps the unit's expansion valve is open beyond its resting position (CmdF1;
        //             valve A to D for address 00 to 03)
        //   heat      coil temperature (mean of pipe in and pipe out) against room temperature,
        //             times the fan speed: what the unit hands over to the room
        // The shares add up to the outdoor power at each power update when indoor states are fresh.
        // While a unit that is on has no weight
        // yet, or no unit has one (the compressor runs on after the last unit is satisfied), the
        // power is divided evenly over the units that are on; with every unit off, over all.
        // Published as custom sensor POWER_SPLIT_SENSOR of each indoor unit, in W. An estimate:
        // inferred from an AJ080RCJ4EG with four AR09RXWXCWKNEU, not checked against a
        // measurement per room.
        const uint16_t POWER_SPLIT_SENSOR = 0xFFF0;
        const uint32_t POWER_SPLIT_TIMEOUT_MS = 120000; // the messages come every 14 s or faster
        const float POWER_SPLIT_VALVE_REST_STEPS = 80.0f;

        struct PowerSplitUnit
        {
            bool on = false;
            uint32_t state_at = 0; // Cmd20
            bool state_seen = false;
            float capacity = 0;
            uint32_t capacity_at = 0;
            bool capacity_seen = false;
            float room = 0, pipe_in = 0, pipe_out = 0;
            uint32_t temperatures_at = 0;
            bool temperatures_seen = false;
            uint32_t fine_temperatures_at = 0; // last complete valid Cmd2F trio
            bool fine_temperatures_seen = false;
            float fan_rpm = 0;
            uint32_t fan_at = 0;
            bool fan_seen = false;
            bool published = false; // a share is standing in its sensor
        };
        std::map<std::string, PowerSplitUnit> power_split_units_;
        // Indoor units that reported what they ask of the outdoor unit (Cmd40), whether or not the
        // power is being split: two or more make a multi split
        std::map<std::string, bool> capacity_units_seen_;
        struct PowerSplitValves
        {
            float steps[4] = {0, 0, 0, 0};
            uint32_t at = 0;
        };
        std::map<std::string, PowerSplitValves> power_split_valves_;
        // The outdoor unit whose power is being divided, and when it last reported it. One bus has
        // one outdoor unit; should a second address report power, it is left out.
        std::string power_split_outdoor_;
        uint32_t power_split_power_at_ = 0;
        bool power_split_power_seen_ = false;

        static bool power_split_fresh(bool seen, uint32_t at, uint32_t now)
        {
            return seen && (uint32_t)(now - at) < POWER_SPLIT_TIMEOUT_MS; // safe across the millis() wraparound
        }

        // Weight of an indoor unit; false while the values it needs are not known
        static bool power_split_weight(const std::string &address, const PowerSplitUnit &unit, uint32_t now, float &weight)
        {
            switch (non_nasa_power_split)
            {
            case NonNasaPowerSplit::Capacity:
                weight = unit.capacity;
                return power_split_fresh(unit.capacity_seen, unit.capacity_at, now);
            case NonNasaPowerSplit::Valve:
            {
                const long port = strtol(address.c_str(), nullptr, 16);
                const auto valves = power_split_valves_.find(power_split_outdoor_);
                if (port < 0 || port > 3 || valves == power_split_valves_.end() ||
                    !power_split_fresh(true, valves->second.at, now))
                    return false;
                const float steps = valves->second.steps[port];
                weight = steps > POWER_SPLIT_VALVE_REST_STEPS ? steps - POWER_SPLIT_VALVE_REST_STEPS : 0.0f;
                return true;
            }
            case NonNasaPowerSplit::Heat:
                weight = fabsf((unit.pipe_in + unit.pipe_out) / 2.0f - unit.room) * unit.fan_rpm;
                return power_split_fresh(unit.temperatures_seen, unit.temperatures_at, now) &&
                       power_split_fresh(unit.fan_seen, unit.fan_at, now);
            default:
                return false;
            }
        }

        // Zero for a unit whose share is no longer kept up to date, so that an energy sensor that
        // integrates it stops counting
        static void power_split_clear(MessageTarget *target, const std::string &address, PowerSplitUnit &unit)
        {
            if (!unit.published)
                return;
            target->set_custom_sensor(address, POWER_SPLIT_SENSOR, 0.0f);
            unit.published = false;
        }

        // Called regularly, independently of the next power frame. Stop integrating stale shares.
        static void power_split_expire(MessageTarget *target, uint32_t now)
        {
            if (!power_split_power_seen_)
                return;
            const bool outdoor_expired = !power_split_fresh(true, power_split_power_at_, now);
            if (outdoor_expired)
            {
                power_split_power_seen_ = false;
                power_split_outdoor_.clear();
            }
            for (auto &entry : power_split_units_)
            {
                if (outdoor_expired || !power_split_fresh(entry.second.state_seen, entry.second.state_at, now))
                    power_split_clear(target, entry.first, entry.second);
            }
        }

        static void publish_power_split(MessageTarget *target, const std::string &outdoor, float power_w, uint32_t now)
        {
            if (non_nasa_power_split == NonNasaPowerSplit::Off)
                return;
            power_split_expire(target, now);
            if (power_split_power_seen_ && outdoor != power_split_outdoor_)
                return;
            power_split_outdoor_ = outdoor;
            power_split_power_at_ = now;
            power_split_power_seen_ = true;

            int known_units = 0, running = 0;
            bool weights_known = true;
            float weight_sum = 0;
            for (auto &entry : power_split_units_)
            {
                PowerSplitUnit &unit = entry.second;
                if (!power_split_fresh(unit.state_seen, unit.state_at, now))
                {
                    // Fell silent: it no longer takes part
                    power_split_clear(target, entry.first, unit);
                    continue;
                }
                known_units++;
                if (!unit.on)
                    continue;
                running++;
                float weight = 0;
                if (power_split_weight(entry.first, unit, now, weight))
                    weight_sum += weight;
                else
                    weights_known = false;
            }
            if (known_units == 0)
                return;
            for (auto &entry : power_split_units_)
            {
                PowerSplitUnit &unit = entry.second;
                if (!power_split_fresh(unit.state_seen, unit.state_at, now))
                    continue;
                float share_w;
                if (running == 0)
                    share_w = power_w / known_units; // standby
                else if (!unit.on)
                    share_w = 0;
                else if (weights_known && weight_sum > 0)
                {
                    float weight = 0;
                    power_split_weight(entry.first, unit, now, weight);
                    share_w = power_w * weight / weight_sum;
                }
                else
                    share_w = power_w / running;
                target->set_custom_sensor(entry.first, POWER_SPLIT_SENSOR, share_w);
                unit.published = true;
            }
        }

        static void publish_power_and_energy(MessageTarget *target, const std::string &address, float power_w, uint32_t now)
        {
            target->set_outdoor_instantaneous_power(address, power_w);
            publish_power_split(target, address, power_w, now);
            // Trapezoidal integration; the helper handles wraparound, the first update and long gaps.
            // The sensor has the filter multiply: 0.001 and the unit kWh, so Wh are published.
            CumulativeEnergyTracker &tracker = cumulative_energy_trackers_[address];
            update_cumulative_energy_tracker(tracker, power_w, now);

            EnergyCounter &counter = energy_counters_[address];
            double grown = tracker.accumulated_energy_kwh - counter.last_integrated_kwh;
            counter.last_integrated_kwh = tracker.accumulated_energy_kwh;
            if (grown < 0.0)
                grown = 0.0;
            if (counter.following && (uint32_t)(now - counter.last_seen_ms) >= ENERGY_COUNTER_TIMEOUT_MS)
            {
                counter.following = false; // CmdC5 stopped
                counter.last_steps = -1;
            }
            if (counter.following)
            {
                // No further than the step the counter is in
                const double room = ENERGY_COUNTER_STEP_KWH - counter.since_step_kwh;
                if (grown > room)
                    grown = room > 0.0 ? room : 0.0;
                counter.since_step_kwh += grown;
            }
            counter.published_kwh += grown;
            target->set_outdoor_cumulative_energy(address, static_cast<float>(counter.published_kwh * 1000.0));
        }

        std::vector<std::string> non_nasa_suggestions()
        {
            std::vector<std::string> suggestions;
            char line[240];
            const uint32_t now = millis();
            if (!non_nasa_energy_counter)
            {
                for (const auto &pair : energy_counters_)
                {
                    if (!pair.second.hinted)
                        continue;
                    snprintf(line, sizeof(line),
                             "Outdoor unit %s counts its own energy. Add 'non_nasa_energy_counter: true' and the "
                             "energy sensor follows that counter.",
                             pair.first.c_str());
                    suggestions.push_back(line);
                }
            }
            if (!non_nasa_mains_voltage_auto)
            {
                for (const auto &pair : mains_seen_)
                {
                    if (!mains_estimate_fresh(pair.second, now))
                        continue;
                    // Only suggest when F3 is the currently selected, fresh power source,
                    // including explicitly configured sources and automatic timeout fallback.
                    const auto sources = power_sources_.find(pair.first);
                    if (sources == power_sources_.end() ||
                        !power_source_selected(sources->second, NonNasaPowerSource::CmdF3, now))
                        continue;
                    snprintf(line, sizeof(line),
                             "Outdoor unit %s: estimated mains voltage from DC link is about %.0f V, the power estimate uses %.0f V. "
                             "Add 'non_nasa_mains_voltage: auto' to follow the estimate (experimental).",
                             pair.first.c_str(), pair.second.voltage_v, non_nasa_mains_voltage);
                    suggestions.push_back(line);
                }
            }
            if (non_nasa_power_split == NonNasaPowerSplit::Off && capacity_units_seen_.size() >= 2)
            {
                snprintf(line, sizeof(line),
                         "%u indoor units share one outdoor unit. Add 'non_nasa_power_split: capacity' for an "
                         "estimated power per indoor unit (experimental).",
                         (unsigned)capacity_units_seen_.size());
                suggestions.push_back(line);
            }
            return suggestions;
        }

        // Takes a reading of the unit's own energy counter (CmdC5)
        static void update_energy_counter(MessageTarget *target, const std::string &address, int steps, uint32_t now)
        {
            EnergyCounter &counter = energy_counters_[address];
            if (!non_nasa_energy_counter)
            {
                // The option is off: only tell the user, once, that this unit seems to have a counter
                const bool stepped = counter.last_steps >= 0 && steps > counter.last_steps &&
                                     steps - counter.last_steps <= ENERGY_COUNTER_MAX_STEPS;
                counter.last_steps = steps;
                if (stepped && !counter.hinted)
                {
                    counter.hinted = true;
                    LOGI("Unit %s seems to count its own energy (CmdC5 went up to %.1f kWh). "
                         "non_nasa_energy_counter: true lets the energy sensor follow that counter.",
                         address.c_str(), steps * ENERGY_COUNTER_STEP_KWH);
                }
                return;
            }
            int risen = counter.last_steps < 0 ? 0 : steps - counter.last_steps;
            // One byte: after 255 (25.5 kWh since the unit was switched on) the counter goes on from 0
            if (risen < 0 && risen + 256 <= ENERGY_COUNTER_MAX_STEPS)
                risen += 256;
            counter.last_steps = steps;
            counter.last_seen_ms = now;
            if (risen > ENERGY_COUNTER_MAX_STEPS)
            {
                counter.following = false; // not a count of energy after all
                return;
            }
            if (risen < 0)
            {
                counter.since_step_kwh = 0.0; // switched off: the counter starts a new step
                return;
            }
            if (risen == 0)
                return;
            if (counter.following)
            {
                // Set the published energy to the counter: add what the step lacked
                const double missing = risen * ENERGY_COUNTER_STEP_KWH - counter.since_step_kwh;
                if (missing > 0.0)
                    counter.published_kwh += missing;
                target->set_outdoor_cumulative_energy(address, static_cast<float>(counter.published_kwh * 1000.0));
            }
            // The first step seen: how far the counter was into it is not known, so nothing is added
            counter.following = true;
            counter.since_step_kwh = 0.0;
        }

        // Energy calculation constants
        // MIN_DELTA_MS: Minimum time delta between energy updates (100ms)
        //   - Skips calculations for very small intervals (negligible energy)
        //   - Reduces unnecessary CPU usage and improves precision
        // MAX_DELTA_MS: Maximum time delta between energy updates (1 hour)
        //   - Caps maximum delta to avoid huge increments from stale data
        //   - Prevents unrealistic energy calculations from long gaps
        constexpr uint32_t MIN_DELTA_MS = 100;     // Minimum 100ms between energy updates
        constexpr uint32_t MAX_DELTA_MS = 3600000; // Maximum 1 hour (3600000 ms) between updates

        // Helper function to update cumulative energy tracker
        // This function handles all edge cases: wraparound, first update, time delta validation, and energy calculation
        // Uses trapezoidal rule for energy calculation: Energy = Average_Power (W) × Time (hours)
        // Returns true if energy was calculated and tracker was updated, false otherwise
        static bool update_cumulative_energy_tracker(CumulativeEnergyTracker &tracker, float current_power_w, uint32_t now)
        {
            // Clamp power to non-negative: HVAC systems consume power (positive values)
            // Negative values would indicate measurement error or sensor issues
            if (current_power_w < 0.0f)
            {
                if (debug_log_messages)
                {
                    LOGW("Cmd8D: Negative power detected (%.2f W), clamping to 0", current_power_w);
                }
                current_power_w = 0.0f;
            }

            // Handle first update: just store values, don't calculate energy yet
            if (!tracker.has_previous_update)
            {
                tracker.last_power_w = current_power_w;
                tracker.last_update_time_ms = now;
                tracker.has_previous_update = true;
                return false; // No energy calculated on first update
            }

            // Calculate time delta, handling millis() wraparound (occurs every ~49.7 days)
            uint32_t delta_ms;
            if (now >= tracker.last_update_time_ms)
            {
                delta_ms = now - tracker.last_update_time_ms;
            }
            else
            {
                // Wraparound detected: calculate from last_update_time_ms to UINT32_MAX, then from 0 to now
                delta_ms = (UINT32_MAX - tracker.last_update_time_ms) + now + 1;
            }

            // Validate time delta: skip if too small (negligible energy) or too large (stale data)
            if (delta_ms < MIN_DELTA_MS)
            {
                return false; // Skip calculation for very small intervals
            }
            if (delta_ms > MAX_DELTA_MS)
            {
                if (debug_log_messages)
                {
                    LOGW("Cmd8D: Large time delta detected (%" PRIu32 " ms, ~%.1f hours), capping to 1 hour", delta_ms, delta_ms / 3600000.0f);
                }
                delta_ms = MAX_DELTA_MS; // Cap to 1 hour
            }

            // Calculate energy using trapezoidal rule: Energy = Average_Power (W) × Time (hours)
            // Average power = (last_power + current_power) / 2
            // Time in hours = delta_ms / (1000 * 3600)
            // Energy in kWh = (Average_Power (W) × Time (hours)) / 1000
            double average_power_w = (static_cast<double>(tracker.last_power_w) + static_cast<double>(current_power_w)) / 2.0;
            double time_hours = static_cast<double>(delta_ms) / 3600000.0; // Convert ms to hours
            double energy_kwh = (average_power_w * time_hours) / 1000.0;   // Convert W×h to kWh

            // Accumulate energy
            tracker.accumulated_energy_kwh += energy_kwh;

            // Update tracker state
            tracker.last_power_w = current_power_w;
            tracker.last_update_time_ms = now;

            return true; // Energy was calculated and tracker was updated
        }
        std::list<NonNasaRequestQueueItem> nonnasa_requests;

        // Control fields carried by both B0 requests and Cmd20 status messages.
        enum NonNasaControlField : uint8_t
        {
            CONTROL_FIELD_TARGET_TEMP = 1,
            CONTROL_FIELD_FANSPEED = 2,
            CONTROL_FIELD_MODE = 4,
            CONTROL_FIELD_POWER = 8,
            CONTROL_FIELD_WIND_DIRECTION = 16,
            CONTROL_FIELD_ALL = 31
        };

        static uint8_t command20_changed_fields(const NonNasaCommand20 &a, const NonNasaCommand20 &b)
        {
            uint8_t changed = 0;
            if (a.target_temp.unit != b.target_temp.unit || a.target_temp.temperature != b.target_temp.temperature)
                changed |= CONTROL_FIELD_TARGET_TEMP;
            if (a.fanspeed != b.fanspeed)
                changed |= CONTROL_FIELD_FANSPEED;
            if (a.mode != b.mode)
                changed |= CONTROL_FIELD_MODE;
            if (a.power != b.power)
                changed |= CONTROL_FIELD_POWER;
            if (a.wind_direction != b.wind_direction)
                changed |= CONTROL_FIELD_WIND_DIRECTION;
            return changed;
        }

        static uint8_t request_matching_fields(const NonNasaRequest &request, const NonNasaCommand20 &command20)
        {
            uint8_t matching = 0;
            if (request.target_temp.unit == command20.target_temp.unit && request.target_temp.temperature == command20.target_temp.temperature)
                matching |= CONTROL_FIELD_TARGET_TEMP;
            if (request.fanspeed == command20.fanspeed)
                matching |= CONTROL_FIELD_FANSPEED;
            if (request.mode == command20.mode)
                matching |= CONTROL_FIELD_MODE;
            if (request.power == command20.power)
                matching |= CONTROL_FIELD_POWER;
            if (request.wind_direction == command20.wind_direction)
                matching |= CONTROL_FIELD_WIND_DIRECTION;
            return matching;
        }

        // Requests confirmed by a Cmd54 control acknowledgement that the indoor unit hasn't fully
        // reported in a Cmd20 yet. Used as the base for follow-up commands, so a command arriving in that
        // window (up to one Cmd20 interval) doesn't revert the acknowledged change with stale Cmd20 values.
        // Tracked per field: once Cmd20 shows a field changing from the state it reported when the request
        // was acknowledged (the change being applied, the unit reporting it differently, or another
        // controller changing it), Cmd20 is up to date for that field and is used for it instead. Fields
        // Cmd20 hasn't changed yet (e.g. an intermediate state) keep the acknowledged value.
        struct NonNasaAcknowledgedRequest
        {
            NonNasaRequest request;
            uint32_t time;
            bool has_status_at_ack;
            NonNasaCommand20 status_at_ack;
            uint8_t cmd20_fields; // fields for which Cmd20 is up to date again
        };
        static std::map<std::string, NonNasaAcknowledgedRequest> acknowledged_requests_;
        static const uint32_t ACKNOWLEDGED_REQUEST_TIMEOUT_MS = 5000;

        // Most recent Cmd20 per address (last_command20s_ isn't updated while a request is pending).
        static std::map<std::string, NonNasaCommand20> latest_command20s_;

        // Data bytes 4-11 of control messages recently sent to each address. Cmd54 echoes these, so an
        // acknowledgement that matches one of them, but not the request awaiting acknowledgement, is a
        // delayed or duplicate acknowledgement for an earlier message.
        typedef std::array<uint8_t, 8> NonNasaControlPayload;
        struct NonNasaSentPayload
        {
            NonNasaControlPayload data;
            uint32_t time;
        };
        static std::map<std::string, std::vector<NonNasaSentPayload>> recent_sent_payloads_;
        static const uint32_t RECENT_SENT_PAYLOAD_MS = 15000;
        static const size_t RECENT_SENT_PAYLOAD_MAX = 8;

        static NonNasaControlPayload request_payload(const NonNasaRequest &request)
        {
            NonNasaRequest copy = request;
            auto data = copy.encode();
            NonNasaControlPayload payload;
            std::copy(data.begin() + 4, data.begin() + 12, payload.begin());
            return payload;
        }

        static void forget_old_sent_payloads(std::vector<NonNasaSentPayload> &sent, uint32_t now)
        {
            sent.erase(std::remove_if(sent.begin(), sent.end(), [&](const NonNasaSentPayload &p)
                                      { return now - p.time > RECENT_SENT_PAYLOAD_MS; }),
                       sent.end());
        }

        static void remember_sent_payload(const std::string &address, const NonNasaControlPayload &payload, uint32_t now)
        {
            auto &sent = recent_sent_payloads_[address];
            forget_old_sent_payloads(sent, now);
            sent.push_back({payload, now});
            if (sent.size() > RECENT_SENT_PAYLOAD_MAX)
                sent.erase(sent.begin());
        }

        static bool recently_sent(const std::string &address, const NonNasaControlPayload &payload, uint32_t now)
        {
            auto it = recent_sent_payloads_.find(address);
            if (it == recent_sent_payloads_.end())
                return false;
            forget_old_sent_payloads(it->second, now);
            for (const auto &p : it->second)
            {
                if (p.data == payload)
                    return true;
            }
            return false;
        }

        static bool request_matches_command20(const NonNasaRequest &request, const NonNasaCommand20 &command20)
        {
            return request.target_temp.unit == command20.target_temp.unit &&
                   request.target_temp.temperature == command20.target_temp.temperature &&
                   request.fanspeed == command20.fanspeed &&
                   request.mode == command20.mode &&
                   request.power == command20.power &&
                   request.wind_direction == command20.wind_direction;
        }

        bool controller_registered = false;
        bool indoor_unit_awake = true;

        uint8_t build_checksum(std::vector<uint8_t> &data)
        {
            uint8_t sum = data[1];
            for (uint8_t i = 2; i < 12; i++)
            {
                sum = sum ^ data[i];
            }
            return sum;
        }

        std::string temperature_unit_to_string(TemperatureUnit unit)
        {
            switch (unit)
            {
            case TemperatureUnit::Celsius:    return "°C";
            case TemperatureUnit::Fahrenheit: return "°F";
            default:                          return "°C";
            }
        }

        Temperature Temperature::decode(uint8_t data)
        {
            bool is_fahrenheit = (data >> 7) & 1;
            if (is_fahrenheit)
                return { TemperatureUnit::Fahrenheit, static_cast<uint8_t>(data - 128) };
            else
                return { TemperatureUnit::Celsius, static_cast<uint8_t>(data - 55) };
        }

        uint8_t Temperature::encode()
        {
            switch (unit)
            {
            case TemperatureUnit::Celsius:    return temperature;
            case TemperatureUnit::Fahrenheit: return temperature - 59;
            default:                          return temperature;
            }
        }

        std::string Temperature::to_string()
        {
            std::string str;
            str += std::to_string(temperature);
            str += temperature_unit_to_string(unit);
            return str;
        }

        float Temperature::to_celsius()
        {
            switch (unit)
            {
            case TemperatureUnit::Celsius:    return temperature;
            case TemperatureUnit::Fahrenheit: return ((temperature - 32) * 5.0) / 9.0;
            default:                          return temperature;
            }
        }

        void Temperature::set_from_celsius(float celsius)
        {
            switch (unit)
            {
            case TemperatureUnit::Celsius:
            {
                temperature = celsius;
                break;
            }
            case TemperatureUnit::Fahrenheit:
            {
                temperature = (uint8_t)std::round((celsius * (9.0 / 5.0) ) + 32);
                break;
            }
            default:
            {
                temperature = celsius;
                break;
            }
            }
        }

        std::string NonNasaCommand20::to_string()
        {
            std::string str;
            str += "target_temp:" + target_temp.to_string() + "; ";
            str += "room_temp:" + room_temp.to_string() + "; ";
            str += "pipe_in:" + pipe_in.to_string() + "; ";
            str += "pipe_out:" + pipe_out.to_string() + "; ";
            str += "power:" + std::to_string(power ? 1 : 0) + "; ";
            str += "wind_direction:" + std::to_string((uint8_t)wind_direction) + "; ";
            str += "fanspeed:" + std::to_string((uint8_t)fanspeed) + "; ";
            str += "mode:" + long_to_hex((uint8_t)mode);
            return str;
        }

        std::string NonNasaCommand2F::to_string()
        {
            std::string str;
            str += "room_temp:" + std::to_string(room_temp) + "; ";
            str += "pipe_in:" + std::to_string(pipe_in) + "; ";
            str += "pipe_out:" + std::to_string(pipe_out);
            return str;
        }

        std::string NonNasaCommand23::to_string()
        {
            std::string str;
            str += "windfree:" + std::to_string(windfree ? 1 : 0) + "; ";
            str += "quiet:" + std::to_string(quiet ? 1 : 0) + "; ";
            str += "fast:" + std::to_string(fast ? 1 : 0);
            return str;
        }

        std::string NonNasaCommandC0::to_string()
        {
            std::string str;
            str += "ou_operation_mode:" + long_to_hex((uint8_t)outdoor_unit_operation_mode) + "; ";
            str += "ou_4way_valve:" + std::to_string(outdoor_unit_4_way_valve ? 1 : 0) + "; ";
            str += "ou_hot_gas_bypass:" + std::to_string(outdoor_unit_hot_gas_bypass ? 1 : 0) + "; ";
            str += "ou_compressor:" + std::to_string(outdoor_unit_compressor ? 1 : 0) + "; ";
            str += "ou_ac_fan:" + std::to_string(outdoor_unit_ac_fan ? 1 : 0) + "; ";
            str += "ou_outdoor_temp:" + outdoor_unit_outdoor_temp.to_string() + "; ";
            str += "ou_discharge_temp:" + outdoor_unit_discharge_temp.to_string() + "; ";
            str += "ou_condenser_mid_temp:" + outdoor_unit_condenser_mid_temp.to_string();
            return str;
        }

        std::string NonNasaCommandC1::to_string()
        {
            std::string str;
            str += "ou_sump_temp:" + outdoor_unit_sump_temp.to_string();
            return str;
        }

        std::string NonNasaCommand8D::to_string()
        {
            std::string str;
            str += "inverter_current[A]:" + std::to_string(inverter_current_a) + "; ";
            str += "inverter_voltage[V]:" + std::to_string(inverter_voltage_v) + "; ";
            str += "inverter_power[W]:" + std::to_string(inverter_power_w);
            return str;
        }

        std::string NonNasaCommandF0::to_string()
        {
            std::string str;
            str += "ou_freeze_protection:" + std::to_string(outdoor_unit_freeze_protection ? 1 : 0) + "; ";
            str += "ou_heating_overload:" + std::to_string(outdoor_unit_heating_overload ? 1 : 0) + "; ";
            str += "ou_defrost_control:" + std::to_string(outdoor_unit_defrost_control ? 1 : 0) + "; ";
            str += "ou_discharge_protection:" + std::to_string(outdoor_unit_discharge_protection ? 1 : 0) + "; ";
            str += "ou_current_control:" + std::to_string(outdoor_unit_current_control ? 1 : 0) + "; ";
            str += "inverter_order_frequency[Hz]:" + std::to_string(inverter_order_frequency_hz) + "; ";
            str += "inverter_target_frequency[Hz]:" + std::to_string(inverter_target_frequency_hz) + "; ";
            str += "inverter_current_frequency[Hz]:" + std::to_string(inverter_current_frequency_hz) + "; ";
            str += "ou_bldc_fan:" + std::to_string(outdoor_unit_bldc_fan ? 1 : 0) + "; ";
            str += "ou_error_code:" + std::to_string(outdoor_unit_error_code);
            return str;
        }

        std::string NonNasaCommandF1::to_string()
        {
            std::string str;
            str += "Electronic Expansion Valves: ";
            str += "EEV_A:" + std::to_string(outdoor_unit_EEV_A) + "; ";
            str += "EEV_B:" + std::to_string(outdoor_unit_EEV_B) + "; ";
            str += "EEV_C:" + std::to_string(outdoor_unit_EEV_C) + "; ";
            str += "EEV_D:" + std::to_string(outdoor_unit_EEV_D);
            return str;
        }

        std::string NonNasaCommandA5::to_string()
        {
            return "input_power[W]:" + std::to_string(input_power_w);
        }

        std::string NonNasaCommandC5::to_string()
        {
            return "energy_steps[0.1kWh]:" + std::to_string(energy_steps);
        }

        std::string NonNasaCommandF3::to_string()
        {
            std::string str;
            str += "inverter_max_frequency[Hz]:" + std::to_string(inverter_max_frequency_hz) + "; ";
            str += "inverter_total_capacity_requirement[kW]:" + std::to_string(inverter_total_capacity_requirement_kw) + "; ";
            str += "inverter_current[ADC]:" + std::to_string(inverter_current_a) + "; ";
            str += "inverter_voltage[VDC]:" + std::to_string(inverter_voltage_v) + "; ";
            str += "inverter_power[W]:" + std::to_string(inverter_power_w);
            return str;
        }

        std::string NonNasaDataPacket::to_string()
        {
            std::string str;
            str += "{";
            str += "src:" + src + ";";
            str += "dst:" + dst + ";";
            str += "cmd:" + long_to_hex((uint8_t)cmd) + ";";
            switch (cmd)
            {
            case NonNasaCommand::Cmd20:
            {
                str += "command20:{" + command20.to_string() + "}";
                break;
            }
            case NonNasaCommand::Cmd2F:
            {
                str += "command2F:{" + command2F.to_string() + "}";
                break;
            }
            case NonNasaCommand::Cmd23:
            {
                str += "command23:{" + command23.to_string() + "}";
                break;
            }
            case NonNasaCommand::CmdC0:
            {
                str += "commandC0:{" + commandC0.to_string() + "}";
                break;
            }
            case NonNasaCommand::CmdC1:
            {
                str += "commandC1:{" + commandC1.to_string() + "}";
                break;
            }
            case NonNasaCommand::CmdC6:
            {
                str += "commandC6:{" + commandC6.to_string() + "}";
                break;
            }
            case NonNasaCommand::Cmd8D:
            {
                str += "command8D:{" + command8D.to_string() + "}";
                break;
            }
            case NonNasaCommand::CmdA5:
            {
                str += "commandA5:{" + commandA5.to_string() + "}";
                break;
            }
            case NonNasaCommand::CmdC5:
            {
                str += "commandC5:{" + commandC5.to_string() + "}";
                break;
            }
            case NonNasaCommand::CmdF0:
            {
                str += "commandF0:{" + commandF0.to_string() + "}";
                break;
            }
            case NonNasaCommand::CmdF1:
            {
                str += "commandF1:{" + commandF1.to_string() + "}";
                break;
            }
            case NonNasaCommand::CmdF3:
            {
                str += "commandF3:{" + commandF3.to_string() + "}";
                break;
            }
            default:
            {
                str += "raw:" + commandRaw.to_string();
                break;
            }
            }

            str += "}";
            return str;
        }

        DecodeResult NonNasaDataPacket::decode(std::vector<uint8_t> &data)
        {
            // Stream-safe: wait until we have at least 14 bytes
            if (data.size() < 14)
                return {DecodeResultType::Fill, 0};

            // Only examine the first 14 bytes (buffer may contain more)
            // Frame format: 0x32 .... 0x34 (14 bytes total)
            if (data[0] != 0x32)
                return {DecodeResultType::Discard, 1};

            if (data[13] != 0x34)
                return {DecodeResultType::Discard, 1};

            // Validate checksum against first 14 bytes
            uint8_t crc_expected = build_checksum(data); // uses bytes [1..11]
            uint8_t crc_actual = data[12];

            if (crc_actual != crc_expected)
            {
                if (debug_log_undefined_messages)
                    LOGW("NonNASA: invalid crc - got %d but should be %d: %s",
                         crc_actual, crc_expected,
                         bytes_to_hex(std::vector<uint8_t>(data.begin(), data.begin() + 14)).c_str());

                // resync gently (consume 1) - safer in streams
                return {DecodeResultType::Discard, 1};
            }

            // Decode using first 14 bytes
            src = long_to_hex(data[1]);
            dst = long_to_hex(data[2]);

            cmd = (NonNasaCommand)data[3];
            switch (cmd)
            {
            case NonNasaCommand::Cmd20:
                command20.target_temp = Temperature::decode(data[4]);
                command20.room_temp = Temperature::decode(data[5]);
                command20.pipe_in = Temperature::decode(data[6]);
                command20.wind_direction = (NonNasaWindDirection)((data[7]) >> 3);
                command20.fanspeed = (NonNasaFanspeed)((data[7] & 0b00000111));
                // Bit 0x10 of this byte is a defrost flag in the definitions of the service software,
                // not a part of the mode
                command20.mode = (NonNasaMode)(data[8] & 0b00101111);
                command20.defrost = data[8] & 0b00010000;
                command20.power = data[8] & 0b10000000;
                command20.thermo_on = data[9] & 0b00001100;
                command20.error_mask = data[10];
                // Inferred from logs of AR09RXWXCWKNEU units: set on units that show the filter sign,
                // cleared by "filter reset" on the remote. The wired remote protocol has the same bit.
                command20.filter_warning = data[9] & 0b00010000;
                command20.pipe_out = Temperature::decode(data[11]);

                if (command20.wind_direction == (NonNasaWindDirection)0)
                    command20.wind_direction = NonNasaWindDirection::Stop;

                return {DecodeResultType::Processed, 14};

            case NonNasaCommand::Cmd2F:
                // Inferred from logs of AR09RXWXCWKNEU units: signed 16 bit values in 0.1 degrees
                // Celsius. Bytes 6-7, 8-9 and 10-11 follow the room, pipe in and pipe out
                // temperatures of Cmd20. Bytes 4-5 are the target the unit itself works with (the
                // set temperature plus an offset while heating) and are not used.
                command2F.room_temp = (float)(int16_t)((data[6] << 8) | data[7]) / 10;
                command2F.pipe_in = (float)(int16_t)((data[8] << 8) | data[9]) / 10;
                command2F.pipe_out = (float)(int16_t)((data[10] << 8) | data[11]) / 10;
                return {DecodeResultType::Processed, 14};

            case NonNasaCommand::Cmd23:
                // Inferred from logs of AR09RXWXCWKNEU units while the options were switched with the
                // remote. The bits follow the remote within about 10 seconds.
                command23.fan_rpm = (uint16_t)data[7] * 10; // 0 while the fan stands, 320 to 1200 seen
                command23.windfree = data[4] & 0b00010000;
                command23.quiet = data[4] & 0b00100000;
                command23.fast = (data[4] & 0b00000011) == 0b00000011;
                return {DecodeResultType::Processed, 14};

            case NonNasaCommand::CmdC0:
                commandC0.outdoor_unit_operation_mode = data[4];
                commandC0.outdoor_unit_4_way_valve = data[6] & 0b10000000;
                commandC0.outdoor_unit_hot_gas_bypass = data[6] & 0b00100000;
                commandC0.outdoor_unit_compressor = data[6] & 0b00000100;
                commandC0.outdoor_unit_ac_fan = data[7] & 0b00000011;
                commandC0.outdoor_unit_outdoor_temp = Temperature::decode(data[8]);
                commandC0.outdoor_unit_discharge_temp = Temperature::decode(data[10]);
                commandC0.outdoor_unit_condenser_mid_temp = Temperature::decode(data[11]);
                return {DecodeResultType::Processed, 14};

            case NonNasaCommand::CmdC1:
                commandC1.outdoor_unit_sump_temp = Temperature::decode(data[8]);
                return {DecodeResultType::Processed, 14};

            case NonNasaCommand::CmdC6:
                commandC6.control_status = data[4];
                return {DecodeResultType::Processed, 14};

            case NonNasaCommand::Cmd8D:
                // Cmd8D from outdoor unit - contains power/energy data
                // Format: current raw value = data[8], voltage = data[10] * 2
                //
                // Power calculation consistency explanation:
                // The current sensor has a filter (multiply: 0.1) that will apply to the published current value.
                // To maintain the fundamental relationship: published_power = published_current × published_voltage,
                // we must apply the same 0.1 multiplier to the power calculation.
                //
                // Example: raw_current=100, raw_voltage=120 (raw)
                //   - Calculated current = 100 / 10 = 10A
                //   - Published current = 10 * 0.1 = 1A (after filter)
                //   - Calculated voltage = 120 * 2 = 240V
                //   - Published voltage = 240V (no filter)
                //   - Calculated power = (100 / 10) * 0.1 * (120 * 2) = 1 * 240 = 240W
                //   - Published power = 240W
                //   - Verification: 1A × 240V = 240W ✓
                //
                command8D.inverter_current_a = (float)data[8] / 10;                                              // Current in Amps (raw value / 10)
                command8D.inverter_voltage_v = (float)data[10] * 2;                                              // Voltage in Volts (raw value * 2)
                command8D.inverter_power_w = command8D.inverter_current_a * 0.1f * command8D.inverter_voltage_v; // Power in Watts
                // The outdoor units of some single splits (seen with AR12RXWXCWKNEU indoor units and
                // reported by another user) send a Cmd8D with the state of the indoor unit instead:
                // byte 4 power and mode (81, 82, 01, 02, 22), byte 5 fan, bytes 7-8 room and 9-10 pipe
                // temperature in 0.1 degrees, bytes 6 and 11 always 0. Read as power that gives random
                // figures. No sample of a Cmd8D with power was available to compare with, so only this
                // pattern is taken as the other variant.
                // Include the fan-only bit (0x08); otherwise a fan state can mask CmdF3 for three minutes.
                command8D.holds_power = !((data[4] & 0x0F) != 0 && data[6] == 0 && data[11] == 0);
                return {DecodeResultType::Processed, 14};

            case NonNasaCommand::CmdA5:
                // CmdA5 from outdoor unit: its own input power in W, a 16-bit value. The unit renews
                // it once a minute, as the average of the minute before.
                commandA5.input_power_w = (data[8] << 8) | data[9];
                return {DecodeResultType::Processed, 14};

            case NonNasaCommand::CmdC5:
                // CmdC5 from outdoor unit. On single splits (seen with AR12RXWXCWKNEU and reported
                // for another unit) byte 6 counts the energy used since the unit was switched on, in
                // steps of 0.1 kWh: the figure the remote's Usage option shows. It is back at 0 when
                // the unit is switched off. A multi split (AJ080RCJ4EG) sends CmdC5 all zero.
                commandC5.energy_steps = data[6];
                return {DecodeResultType::Processed, 14};

            case NonNasaCommand::CmdF0:
                commandF0.outdoor_unit_freeze_protection = data[4] & 0b10000000;
                commandF0.outdoor_unit_heating_overload = data[4] & 0b01000000;
                commandF0.outdoor_unit_defrost_control = data[4] & 0b00100000;
                commandF0.outdoor_unit_discharge_protection = data[4] & 0b00010000;
                commandF0.outdoor_unit_current_control = data[4] & 0b00001000;
                commandF0.inverter_order_frequency_hz = data[5];
                commandF0.inverter_target_frequency_hz = data[6];
                commandF0.inverter_current_frequency_hz = data[7];
                commandF0.outdoor_unit_bldc_fan = data[8] & 0b00000011;
                commandF0.outdoor_unit_fan_rpm = (uint16_t)data[8] * 10;
                commandF0.outdoor_unit_four_way_valve = data[9] & 0b01000000;
                // 16 bit, the number the indoor unit displays after the E: 0x022a = 554 was logged
                // while an AR12RXWXCWKNEU showed E554. Byte 10 alone would read 2.
                // With byte 11 zero the value stays what it was before, byte 10 alone, in case a unit
                // sends a one-byte code there. No frame of that kind is known; the cost is that the
                // 16-bit codes 256, 512 and 768 would read 1, 2 and 3.
                if (data[11] == 0)
                    commandF0.outdoor_unit_error_code = data[10];
                else
                    commandF0.outdoor_unit_error_code = ((uint16_t)data[10] << 8) | data[11];
                return {DecodeResultType::Processed, 14};

            case NonNasaCommand::CmdF1:
                commandF1.outdoor_unit_EEV_A = (data[4] * 256) + data[5];
                commandF1.outdoor_unit_EEV_B = (data[6] * 256) + data[7];
                commandF1.outdoor_unit_EEV_C = (data[8] * 256) + data[9];
                commandF1.outdoor_unit_EEV_D = (data[10] * 256) + data[11];
                return {DecodeResultType::Processed, 14};

            case NonNasaCommand::CmdF3:
                commandF3.inverter_max_frequency_hz = data[4];
                commandF3.inverter_total_capacity_requirement_kw = (float)data[5] / 10;
                commandF3.operating_state = data[6] & 0b00011111;
                commandF3.inverter_current_a = (float)data[8] / 10;
                commandF3.inverter_voltage_v = (float)data[9] * 2;
                // An estimate: the current times the configured mains voltage, times the share of it
                // that is real power at that current. The current is the mains current (within 0.1 A
                // of a sub-meter from 2.7 to 11.4 A); the voltage of this message is the DC link of
                // the inverter, about 1.3 times the mains voltage, and some units leave it 0.
                commandF3.inverter_power_w = commandF3.inverter_current_a * non_nasa_mains_voltage *
                                             f3_power_factor(commandF3.inverter_current_a);
                return {DecodeResultType::Processed, 14};

            default:
                commandRaw.length = 14 - 4 - 1;
                {
                    auto begin = data.begin() + 4;
                    std::copy(begin, begin + commandRaw.length, commandRaw.data);
                }
                return {DecodeResultType::Processed, 14};
            }
        }

        uint8_t encode_request_mode(NonNasaMode value)
        {
            switch (value)
            {
            case NonNasaMode::Auto:
                return 0;
            case NonNasaMode::Cool:
                return 1;
            case NonNasaMode::Dry:
                return 2;
            case NonNasaMode::Fan:
                return 3;
            case NonNasaMode::Heat:
                return 4;
                // NORMALVENT: 7
                // EXCHANGEVENT: 15
                // AIRFRESH: 23
                // SLEEP: 31
                // AUTOVENT: 79

            default:
                return 0; // Auto
            }
        }

        uint8_t encode_request_fanspeed(NonNasaFanspeed value)
        {
            switch (value)
            {
            case NonNasaFanspeed::Auto:
                return 0;
            case NonNasaFanspeed::Low:
                return 64;
            case NonNasaFanspeed::Medium:
                return 128;
            case NonNasaFanspeed::Fresh:
            case NonNasaFanspeed::High:
                return 160;
            case NonNasaFanspeed::Turbo:
                return 224;
            default:
                return 0; // Auto
            }
        }

        NonNasaWindDirection swingmode_to_wind_direction(SwingMode swing)
        {
            switch (swing)
            {
            case SwingMode::Fix:
                return NonNasaWindDirection::Stop;
            case SwingMode::Vertical:
                return NonNasaWindDirection::Vertical;
            case SwingMode::Horizontal:
                return NonNasaWindDirection::Horizontal;
            case SwingMode::All:
                return NonNasaWindDirection::FourWay;
            default:
                return NonNasaWindDirection::Stop;
            }
        }

        uint8_t encode_request_wind_direction(NonNasaWindDirection wind_dir)
        {
            switch (wind_dir)
            {
            case NonNasaWindDirection::Stop:
                return 0x1F;
            case NonNasaWindDirection::Vertical:
                return 0x1A;
            case NonNasaWindDirection::Horizontal:
                return 0x1B;
            case NonNasaWindDirection::FourWay:
                return 0x1C;
            default:
                return 0x1F; // Default: swing off
            }
        }

        std::vector<uint8_t> NonNasaRequest::encode()
        {
            std::vector<uint8_t> data{
                0x32,                     // 00 start
                0xD0,                     // 01 src
                (uint8_t)hex_to_int(dst), // 02 dst
                0xB0,                     // 03 cmd
                0x1F,                     // 04 swing
                0x04,                     // 05 ?
                0,                        // 06 temp + fanmode
                0,                        // 07 operation mode
                0,                        // 08 power + individual mode
                0,                        // 09
                0,                        // 10
                0,                        // 11
                0,                        // 12 crc
                0x34                      // 13 end
            };

            // individual seems to deactivate the locale remotes with message "CENTRAL".
            // seems to be like a building management system.
            bool individual = false;

            data[4] = encode_request_wind_direction(wind_direction);
            data[5] = room_temp.encode();
            data[6] = (target_temp.encode() & 31U) | encode_request_fanspeed(fanspeed);
            data[7] = (uint8_t)encode_request_mode(mode);
            if (filter_reset)
                data[7] |= 0x20; // clears the filter counter (Cmd1C page 2) and the filter warning
            data[8] = !power ? (uint8_t)0xC0 : (uint8_t)0xF0;
            data[8] |= (individual ? 6U : 4U);
            data[9] = (uint8_t)0x21;
            data[12] = build_checksum(data);

            return data;
        }

        NonNasaRequest NonNasaRequest::create(std::string dst_address)
        {
            NonNasaRequest request;
            request.dst = dst_address;

            auto it = last_command20s_.find(dst_address);
            if (it != last_command20s_.end())
            {
                auto &last_command20_ = it->second;
                request.room_temp = last_command20_.room_temp;
                request.power = last_command20_.power;
                request.target_temp = last_command20_.target_temp;
                request.fanspeed = last_command20_.fanspeed;
                request.mode = last_command20_.mode;
                request.wind_direction = last_command20_.wind_direction;
            }

            return request;
        }

        NonNasaMode mode_to_nonnasa_mode(Mode value)
        {
            switch (value)
            {
            case Mode::Auto:
                return NonNasaMode::Auto;
            case Mode::Cool:
                return NonNasaMode::Cool;
            case Mode::Dry:
                return NonNasaMode::Dry;
            case Mode::Fan:
                return NonNasaMode::Fan;
            case Mode::Heat:
                return NonNasaMode::Heat;
            default:
                return NonNasaMode::Auto;
            }
        }

        NonNasaFanspeed fanmode_to_nonnasa_fanspeed(FanMode value)
        {
            switch (value)
            {
            case FanMode::High:
                return NonNasaFanspeed::High;
            case FanMode::Mid:
                return NonNasaFanspeed::Medium;
            case FanMode::Low:
                return NonNasaFanspeed::Low;
            case FanMode::Turbo:
                return NonNasaFanspeed::Turbo;
            case FanMode::Auto:
            default:
                return NonNasaFanspeed::Auto;
            }
        }

        void NonNasaProtocol::publish_request(MessageTarget *target, const std::string &address, ProtocolRequest &request)
        {
            // Merge into a single pending request per address (same approach as NasaProtocol).
            // Home Assistant scenes send one call per attribute in quick succession; queueing each
            // as its own full-state B0 frame let them overwrite one another.
            ProtocolRequest &queued = outgoing_queue_[address];

            if (request.mode)
            {
                request.power = true; // ensure system turns on when mode is set
                queued.mode = request.mode;
            }

            if (request.power)
                queued.power = request.power;

            if (request.target_temp)
                queued.target_temp = request.target_temp;

            if (request.fan_mode)
                queued.fan_mode = request.fan_mode;

            if (request.alt_mode)
            {
                // Read only: no control message is known that sets a preset on a Non-NASA unit.
                // The next Cmd20 shows the preset the unit really has again.
                LOGW("Presets are read-only on Non-NASA units: the unit keeps its own preset, set it with the remote");
            }

            if (request.swing_mode)
                queued.swing_mode = request.swing_mode;

            if (request.filter_reset)
                queued.filter_reset = request.filter_reset;
        }

        Mode nonnasa_mode_to_mode(NonNasaMode value)
        {
            switch (value)
            {
            case NonNasaMode::Auto:
            case NonNasaMode::Auto_Heat:
                return Mode::Auto;
            case NonNasaMode::Cool:
                return Mode::Cool;
            case NonNasaMode::Dry:
                return Mode::Dry;
            case NonNasaMode::Fan:
                return Mode::Fan;
            case NonNasaMode::Heat:
                return Mode::Heat;
            default:
                return Mode::Auto;
            }
        }

        // TODO
        WaterHeaterMode nonnasa_water_heater_mode_to_mode(int value)
        {
            switch (value)
            {
            default:
                return WaterHeaterMode::Unknown;
            }
        }

        FanMode nonnasa_fanspeed_to_fanmode(NonNasaFanspeed fanspeed)
        {
            switch (fanspeed)
            {
            case NonNasaFanspeed::Fresh:
            case NonNasaFanspeed::High:
                return FanMode::High;
            case NonNasaFanspeed::Medium:
                return FanMode::Mid;
            case NonNasaFanspeed::Low:
                return FanMode::Low;
            case NonNasaFanspeed::Turbo:
                return FanMode::Turbo;
            default:
            case NonNasaFanspeed::Auto:
                return FanMode::Auto;
            }
        }

        // Cmd28 of an indoor unit: its option codes and its rated capacity. No decoder struct, the
        // message is read from the raw data (data[i] is frame byte i + 4).
        static const NonNasaCommand CMD_IDENTIFICATION = static_cast<NonNasaCommand>(0x28);

        struct IdentificationState
        {
            NonNasaIdentification identification;
            uint8_t halves[3][2][5] = {};
            bool half_seen[3][2] = {};
        };
        static std::map<std::string, IdentificationState> identifications_;

        std::vector<std::string> non_nasa_identification_report()
        {
            std::vector<std::string> report;
            for (const auto &pair : identifications_)
            {
                const NonNasaIdentification &unit = pair.second.identification;
                std::string line;
                const auto add = [&line](const std::string &part)
                {
                    line += line.empty() ? "" : ", ";
                    line += part;
                };
                if (!unit.option_codes[0].empty())
                    add("product option code " + unit.option_codes[0]);
                if (!std::isnan(unit.rated_cooling_kw) && !std::isnan(unit.rated_heating_kw))
                {
                    char capacity[60];
                    snprintf(capacity, sizeof(capacity), "%.1f kW cooling, %.1f kW heating", unit.rated_cooling_kw,
                             unit.rated_heating_kw);
                    add(capacity);
                }
                if (!unit.software.empty())
                    add("software " + unit.software);
                if (!unit.inverter_software.empty())
                    add("inverter software " + unit.inverter_software);
                if (!line.empty())
                    report.push_back("Unit " + pair.first + ": " + line);
            }
            return report;
        }

        std::string non_nasa_option_code(const uint8_t *first_half, const uint8_t *second_half)
        {
            static const char DIGITS[] = "0123456789ABCDEF";
            // Twenty digits, two to a byte, the low nibble first
            bool written = false;
            char digits[20];
            for (int i = 0; i < 10; i++)
            {
                const uint8_t byte = i < 5 ? first_half[i] : second_half[i - 5];
                written = written || byte != 0xff;
                digits[i * 2] = DIGITS[byte & 0x0f];
                digits[i * 2 + 1] = DIGITS[byte >> 4];
            }
            // Four groups of five. The bus leaves out the digit each group begins with: 0, 1, 2 and 3.
            std::string code;
            for (int group = 0; group < 4; group++)
            {
                if (group > 0)
                    code += '-';
                code += DIGITS[group];
                code.append(digits + group * 5, 5);
            }
            return written ? code : "";
        }

        const NonNasaIdentification *non_nasa_identification(const std::string &address)
        {
            const auto found = identifications_.find(address);
            return found == identifications_.end() ? nullptr : &found->second.identification;
        }

        // Software versions, laid out as the field definitions of the service software say.
        // Indoor unit, Cmd21 sub-page 0 (byte 7, low 6 bits): bytes 8-9 database code, byte 10 year
        // and month (a nibble each), byte 11 day (upper 5 bits) and revision (low 3 bits).
        // Outdoor unit, CmdF8: byte 4 page (1 main processor, 2 inverter processor), bytes 5-6
        // database code (12 bits) and a revision letter (0 = A), byte 7 year and month, byte 8 day
        // as two digits. The year is a single digit, taken as 201x.
        static const NonNasaCommand CMD_INDOOR_INFORMATION = static_cast<NonNasaCommand>(0x21);

        static std::string software_date(uint8_t year, uint8_t month, uint8_t day)
        {
            // The year is one hex digit counted from 2010: 7 and 9 on units built in 2017 and 2019,
            // d and e in a log of a unit installed in 2025
            if (month < 1 || month > 12 || day < 1 || day > 31)
                return ""; // not a date: the field holds something else on this unit
            char text[16];
            snprintf(text, sizeof(text), "%04d-%02d-%02d", 2010 + year, month, day);
            return text;
        }

        static void read_software(const NonNasaDataPacket &packet)
        {
            const uint8_t *data = packet.commandRaw.data; // data[i] is frame byte i + 4
            const AddressType type = get_address_type(packet.src);
            char text[40];
            if (packet.cmd == CMD_INDOOR_INFORMATION && type == AddressType::Indoor && (data[3] & 0x3f) == 0)
            {
                const std::string date = software_date(data[6] >> 4, data[6] & 0x0f, data[7] >> 3);
                if (date.empty())
                    return;
                snprintf(text, sizeof(text), "%02X%02X of %s, revision %d", data[4], data[5], date.c_str(), data[7] & 0x07);
                std::string &known = identifications_[packet.src].identification.software;
                if (known == text)
                    return;
                known = text;
                LOGI("Indoor unit %s: software %s", packet.src.c_str(), text);
            }
            else if (packet.cmd == NonNasaCommand::CmdF8 && type == AddressType::Outdoor && (data[0] == 1 || data[0] == 2))
            {
                const uint8_t day_tens = data[4] >> 4, day_ones = data[4] & 0x0f;
                const std::string date = day_tens > 9 || day_ones > 9 ? "" : software_date(data[3] >> 4, data[3] & 0x0f, day_tens * 10 + day_ones);
                if (date.empty())
                    return;
                snprintf(text, sizeof(text), "%d%c of %s", (data[1] << 4) | (data[2] >> 4), 'A' + (data[2] & 0x0f), date.c_str());
                NonNasaIdentification &identification = identifications_[packet.src].identification;
                std::string &known = data[0] == 1 ? identification.software : identification.inverter_software;
                if (known == text)
                    return;
                known = text;
                LOGI("Outdoor unit %s: %s software %s", packet.src.c_str(), data[0] == 1 ? "main" : "inverter", text);
            }
        }

        static void read_identification(const NonNasaDataPacket &packet)
        {
            read_software(packet);
            if (packet.cmd != CMD_IDENTIFICATION || get_address_type(packet.src) != AddressType::Indoor)
                return;

            const uint8_t *data = packet.commandRaw.data;
            const uint8_t page = data[0];
            auto &state = identifications_[packet.src];

            if (page <= 1)
            {
                // Three option codes in turn, each in two halves: page 0 and page 1
                const uint8_t number = data[7];
                if (number < 1 || number > 3)
                    return;
                std::copy(data + 1, data + 6, state.halves[number - 1][page]);
                state.half_seen[number - 1][page] = true;
                if (!state.half_seen[number - 1][0] || !state.half_seen[number - 1][1])
                    return;

                const std::string code = non_nasa_option_code(state.halves[number - 1][0], state.halves[number - 1][1]);
                std::string &known = state.identification.option_codes[number - 1];
                if (code == known)
                    return;
                known = code;
                if (code.empty())
                {
                    return; // never written: nothing to tell
                }
                if (number == 1)
                {
                    LOGI("Indoor unit %s: product option code %s", packet.src.c_str(), code.c_str());
                }
                else
                {
                    LOGI("Indoor unit %s: option code %d is %s", packet.src.c_str(), number, code.c_str());
                }
            }
            else if (page == 2 && data[2] != 0 && data[4] != 0)
            {
                const float cooling = data[2] / 10.0f;
                const float heating = data[4] / 10.0f;
                if (cooling == state.identification.rated_cooling_kw && heating == state.identification.rated_heating_kw)
                    return;
                state.identification.rated_cooling_kw = cooling;
                state.identification.rated_heating_kw = heating;
                LOGI("Indoor unit %s: rated capacity %.1f kW cooling, %.1f kW heating", packet.src.c_str(), cooling, heating);
            }
        }

        DecodeResult try_decode_non_nasa_packet(std::vector<uint8_t> &data)
        {
            return nonpacket_.decode(data);
        }

        void send_requests(MessageTarget *target)
        {
            const uint32_t now = millis();
            for (auto &item : nonnasa_requests)
            {
                if (item.time_sent == 0)
                {
                    item.time_sent = now;
                    remember_sent_payload(item.request.dst, request_payload(item.request), now);
                    target->publish_data(0, item.request.encode());
                }
            }
        }

        void send_register_controller(MessageTarget *target)
        {
            LOGD("Sending controller registration request...");

            // Registers our device as a "controller" with the outdoor unit. This will cause the
            // outdoor unit to poll us with a request_control message approximately every second,
            // which we can reply to with a control message if required.
            std::vector<uint8_t> data{
                0x32, // 00 start
                0xD0, // 01 src
                0xc8, // 02 dst
                0xD1, // 03 cmd (register_device)
                0xD2, // 04 device_type (controller)
                0,    // 05
                0,    // 06
                0,    // 07
                0,    // 08
                0,    // 09
                0,    // 10
                0,    // 11
                0,    // 12 crc
                0x34  // 13 end
            };
            data[12] = build_checksum(data);

            // Send now
            target->publish_data(0, std::move(data));
        }

        void process_non_nasa_packet(MessageTarget *target)
        {
            if (debug_log_undefined_messages)
            {
                LOG_PACKET_RECV("RECV", nonpacket_);
            }

            target->register_address(nonpacket_.src);

            read_identification(nonpacket_);

            // Check if we have a message from the indoor unit. If so, we can assume it is awake.
            if (!indoor_unit_awake && get_address_type(nonpacket_.src) == AddressType::Indoor)
            {
                indoor_unit_awake = true;
            }

            if (nonpacket_.cmd == NonNasaCommand::Cmd20)
            {
                // We may occasionally not receive a control_acknowledgement message when sending a control
                // packet, so as a backup approach check if the state of the device matches that of the
                // sent control packet. This also serves as a backup approach if for some reason a device
                // doesn't send control_acknowledgement messages at all.
                if (debug_log_messages)
                {
                    // signature: same fields -> same signature
                    // Using a small packed int is enough for change detection
                    uint32_t sig = 0;
                    sig ^= ((uint32_t)(nonpacket_.command20.target_temp.temperature & 0x7F));
                    sig ^= ((uint32_t)(nonpacket_.command20.room_temp.temperature & 0x7F)) << 7;
                    sig ^= ((uint32_t)(nonpacket_.command20.pipe_in.temperature & 0x7F)) << 14;
                    sig ^= ((uint32_t)(nonpacket_.command20.pipe_out.temperature & 0x7F)) << 21;
                    sig ^= ((uint32_t)(nonpacket_.command20.power ? 1 : 0)) << 28;
                    sig ^= ((uint32_t)((uint8_t)nonpacket_.command20.mode & 0x0F)) << 29;
                    sig ^= ((uint32_t)((uint8_t)nonpacket_.command20.fanspeed)) * 2654435761u;
                    sig ^= ((uint32_t)((uint8_t)nonpacket_.command20.wind_direction)) * 2246822519u;

                    if (!debug_log_messages_on_change ||
                        log_should_print(log_dedup_key(nonpacket_.src, "nonnasa", 0x0020), (double)sig, 0.0, 0))
                    {

                        LOGI("Cmd20 received: src=%s, wind_direction=%u, target_temp=%s, power=%u, mode=%u, fanspeed=%u",
                            nonpacket_.src.c_str(),
                            static_cast<unsigned>(nonpacket_.command20.wind_direction),
                            nonpacket_.command20.target_temp.to_string().c_str(),
                            static_cast<unsigned>(nonpacket_.command20.power),
                            static_cast<unsigned>(nonpacket_.command20.mode),
                            static_cast<unsigned>(nonpacket_.command20.fanspeed));
                    }
                }

                size_t before_size = nonnasa_requests.size();
                nonnasa_requests.remove_if([&](const NonNasaRequestQueueItem &item)
                                           { return item.time_sent > 0 &&
                                                    nonpacket_.src == item.request.dst &&
                                                    // a filter reset sends the state the unit already reports, so
                                                    // only its Cmd54 confirms it
                                                    !item.request.filter_reset &&
                                                    request_matches_command20(item.request, nonpacket_.command20); });
                size_t after_size = nonnasa_requests.size();
                if (before_size != after_size)
                {
                    LOGD("Cmd20: Removed %zu matching request(s) for %s (backup ack)",
                         before_size - after_size, nonpacket_.src.c_str());
                }

                // Note which fields Cmd20 is up to date for since the last acknowledged request. Once the
                // unit reports the whole request (or every field has changed), Cmd20 is the base again.
                auto acknowledged = acknowledged_requests_.find(nonpacket_.src);
                if (acknowledged != acknowledged_requests_.end())
                {
                    NonNasaAcknowledgedRequest &ack = acknowledged->second;
                    if (ack.has_status_at_ack)
                        ack.cmd20_fields |= command20_changed_fields(ack.status_at_ack, nonpacket_.command20);
                    else
                        ack.cmd20_fields |= request_matching_fields(ack.request, nonpacket_.command20);

                    if (ack.cmd20_fields == CONTROL_FIELD_ALL ||
                        request_matches_command20(ack.request, nonpacket_.command20))
                    {
                        acknowledged_requests_.erase(acknowledged);
                    }
                }
                latest_command20s_[nonpacket_.src] = nonpacket_.command20;
                if (non_nasa_power_split != NonNasaPowerSplit::Off)
                {
                    // For the power split: whether the unit is on, and its temperatures in whole
                    // degrees while Cmd2F does not supply them
                    PowerSplitUnit &split = power_split_units_[nonpacket_.src];
                    const uint32_t split_now = millis();
                    split.on = nonpacket_.command20.power;
                    split.state_at = split_now;
                    split.state_seen = true;
                    if (!split.fine_temperatures_seen ||
                        (uint32_t)(split_now - split.fine_temperatures_at) >= CMD2F_TIMEOUT_MS)
                    {
                        split.room = nonpacket_.command20.room_temp.to_celsius();
                        split.pipe_in = nonpacket_.command20.pipe_in.to_celsius();
                        split.pipe_out = nonpacket_.command20.pipe_out.to_celsius();
                        split.temperatures_at = split_now;
                        split.temperatures_seen = cmd2f_valid(split.room) &&
                                                  cmd2f_valid(split.pipe_in) && cmd2f_valid(split.pipe_out);
                    }
                }

                // A filter reset that is still waiting for its Cmd54 follows the unit's state
                for (auto &item : nonnasa_requests)
                {
                    if (!item.state_from_unit || item.request.dst != nonpacket_.src)
                        continue;
                    item.request.room_temp = nonpacket_.command20.room_temp;
                    item.request.power = nonpacket_.command20.power;
                    item.request.target_temp = nonpacket_.command20.target_temp;
                    item.request.fanspeed = nonpacket_.command20.fanspeed;
                    item.request.mode = nonpacket_.command20.mode;
                    item.request.wind_direction = nonpacket_.command20.wind_direction;
                }

                // If a state update comes through after a control message has been sent, but before it
                // has been acknowledged, it should be ignored. This prevents the UI status bouncing
                // between states after a command has been issued.
                bool pending_control_message = false;
                for (auto &item : nonnasa_requests)
                {
                    if (item.time_sent > 0 && nonpacket_.src == item.request.dst)
                    {
                        pending_control_message = true;
                        break;
                    }
                }

                // Publish EVA (evaporator) temperatures - pipe_in/pipe_out are equivalent to eva_in/eva_out
                // These are sensor readings and should always be published, regardless of pending control messages
                // Compare to CmdC0 and Cmd8D handlers which explicitly do not check for pending control messages
                // Cast to int8_t first to preserve sign (uint8_t wraps negative values), then to float
                // Units that send Cmd2F report these temperatures there with a finer resolution
                const uint32_t cmd20_now = millis();
                if (!cmd2f_fresh(nonpacket_.src, CMD2F_PIPE_IN, cmd20_now))
                    target->set_indoor_eva_in_temperature(nonpacket_.src, nonpacket_.command20.pipe_in.to_celsius());
                if (!cmd2f_fresh(nonpacket_.src, CMD2F_PIPE_OUT, cmd20_now))
                    target->set_indoor_eva_out_temperature(nonpacket_.src, nonpacket_.command20.pipe_out.to_celsius());

                // Filter warning, published under the message number of the NASA filter warning so
                // that the filter_warning binary sensor serves both protocols
                target->set_custom_sensor(nonpacket_.src, 0x4027, nonpacket_.command20.filter_warning ? 1.0f : 0.0f);
                // From the definitions of the service software: defrost flag, the unit asks the
                // compressor to run for it, and the faults of the indoor unit as a bit mask
                target->set_custom_sensor(nonpacket_.src, 0x2008, nonpacket_.command20.defrost ? 1.0f : 0.0f);
                target->set_custom_sensor(nonpacket_.src, 0x2009, nonpacket_.command20.thermo_on ? 1.0f : 0.0f);
                target->set_custom_sensor(nonpacket_.src, 0x200A, (float)nonpacket_.command20.error_mask);

                if (!pending_control_message)
                {
                    last_command20s_[nonpacket_.src] = nonpacket_.command20;
                    target->set_target_temperature(nonpacket_.src, nonpacket_.command20.target_temp.to_celsius());
                    // TODO
                    target->set_water_outlet_target(nonpacket_.src, false);
                    // TODO
                    target->set_target_water_temperature(nonpacket_.src, false);
                    if (!cmd2f_fresh(nonpacket_.src, CMD2F_ROOM, cmd20_now))
                        target->set_room_temperature(nonpacket_.src, nonpacket_.command20.room_temp.to_celsius());
                    target->set_power(nonpacket_.src, nonpacket_.command20.power);
                    // TODO
                    target->set_water_heater_power(nonpacket_.src, false);
                    target->set_mode(nonpacket_.src, nonnasa_mode_to_mode(nonpacket_.command20.mode));
                    // TODO
                    target->set_water_heater_mode(nonpacket_.src, nonnasa_water_heater_mode_to_mode(-0));
                    target->set_fanmode(nonpacket_.src, nonnasa_fanspeed_to_fanmode(nonpacket_.command20.fanspeed));
                    // The preset is not part of Cmd20, it comes with Cmd23. Repeat the last report
                    // while it is fresh (unsigned difference: safe across the millis() wraparound).
                    {
                        auto seen = last_reported_presets_.find(nonpacket_.src);
                        const bool fresh = seen != last_reported_presets_.end() &&
                                           (uint32_t)(millis() - seen->second.at) < CMD23_TIMEOUT_MS;
                        target->set_reported_preset(nonpacket_.src, fresh ? seen->second.preset : ReportedPreset::None);
                    }
                    // Cmd20 swing decode: converting wind_direction to vertical/horizontal booleans
                    target->set_swing_horizontal(nonpacket_.src,
                                                 (nonpacket_.command20.wind_direction == NonNasaWindDirection::Horizontal) ||
                                                     (nonpacket_.command20.wind_direction == NonNasaWindDirection::FourWay));
                    target->set_swing_vertical(nonpacket_.src,
                                               (nonpacket_.command20.wind_direction == NonNasaWindDirection::Vertical) ||
                                                   (nonpacket_.command20.wind_direction == NonNasaWindDirection::FourWay));
                }
            }
            else if (nonpacket_.cmd == NonNasaCommand::Cmd2F)
            {
                // Cmd2F comes from an indoor unit and repeats the temperatures of Cmd20 in 0.1 degrees.
                // Sensor readings, published regardless of pending control messages. A value outside
                // the valid range is skipped; Cmd20 takes that value over once the last valid one is
                // older than the timeout.
                const uint32_t now = millis();
                Cmd2FSeen &seen = cmd2f_seen_[nonpacket_.src];
                if (cmd2f_valid(nonpacket_.command2F.room_temp))
                {
                    seen.at[CMD2F_ROOM] = now;
                    seen.seen[CMD2F_ROOM] = true;
                    target->set_room_temperature(nonpacket_.src, nonpacket_.command2F.room_temp);
                }
                if (cmd2f_valid(nonpacket_.command2F.pipe_in))
                {
                    seen.at[CMD2F_PIPE_IN] = now;
                    seen.seen[CMD2F_PIPE_IN] = true;
                    target->set_indoor_eva_in_temperature(nonpacket_.src, nonpacket_.command2F.pipe_in);
                }
                if (cmd2f_valid(nonpacket_.command2F.pipe_out))
                {
                    seen.at[CMD2F_PIPE_OUT] = now;
                    seen.seen[CMD2F_PIPE_OUT] = true;
                    target->set_indoor_eva_out_temperature(nonpacket_.src, nonpacket_.command2F.pipe_out);
                }
                if (non_nasa_power_split != NonNasaPowerSplit::Off &&
                    cmd2f_valid(nonpacket_.command2F.room_temp) && cmd2f_valid(nonpacket_.command2F.pipe_in) &&
                    cmd2f_valid(nonpacket_.command2F.pipe_out))
                {
                    PowerSplitUnit &split = power_split_units_[nonpacket_.src];
                    split.room = nonpacket_.command2F.room_temp;
                    split.pipe_in = nonpacket_.command2F.pipe_in;
                    split.pipe_out = nonpacket_.command2F.pipe_out;
                    split.temperatures_at = now;
                    split.temperatures_seen = true;
                    split.fine_temperatures_at = now;
                    split.fine_temperatures_seen = true;
                }
            }
            else if (nonpacket_.cmd == NonNasaCommand::Cmd23)
            {
                // Cmd23 comes from an indoor unit and tells which option is active. Read only: no
                // control message is known that sets these options. Only one preset can be shown,
                // WindFree wins over Quiet, Quiet over Fast. The target maps the preset to the value
                // configured for it.
                ReportedPreset preset = ReportedPreset::None;
                if (nonpacket_.command23.windfree)
                    preset = ReportedPreset::WindFree;
                else if (nonpacket_.command23.quiet)
                    preset = ReportedPreset::Quiet;
                else if (nonpacket_.command23.fast)
                    preset = ReportedPreset::Fast;
                ReportedPresetSeen &seen = last_reported_presets_[nonpacket_.src];
                seen.preset = preset;
                seen.at = millis();
                target->set_reported_preset(nonpacket_.src, preset);
                target->set_custom_sensor(nonpacket_.src, 0x2307, (float)nonpacket_.command23.fan_rpm);
                if (non_nasa_power_split != NonNasaPowerSplit::Off)
                {
                    PowerSplitUnit &split = power_split_units_[nonpacket_.src];
                    split.fan_rpm = (float)nonpacket_.command23.fan_rpm;
                    split.fan_at = seen.at;
                    split.fan_seen = true;
                }
            }
            else if (nonpacket_.cmd == NonNasaCommand::Cmd24)
            {
                // Relative humidity at the sensor of the indoor unit, in percent. Published under the
                // message number of the NASA humidity so that room_humidity serves both protocols.
                const uint8_t humidity = nonpacket_.commandRaw.data[9 - 4];
                if (humidity <= 100)
                    target->set_custom_sensor(nonpacket_.src, 0x4038, (float)humidity);
            }
            else if (nonpacket_.cmd == NonNasaCommand::Cmd40)
            {
                // What the indoor unit asks of the outdoor unit. Byte 9: its capacity in the present
                // mode (27 while heating and 21 while cooling on an AR09, 30 while heating on an AR12).
                // Low bits of byte 11: the level, 0 while it asks nothing; in heating 7 below the
                // target, 5 and 4 close above it, 3 in cooling. The outdoor unit counts 7 and 3 as
                // the whole capacity, 5 as 11/16 and 4 as 9/16 of it in the total of CmdF3.
                target->set_custom_sensor(nonpacket_.src, 0x4009, (float)nonpacket_.commandRaw.data[9 - 4]);
                target->set_custom_sensor(nonpacket_.src, 0x400B, (float)(nonpacket_.commandRaw.data[11 - 4] & 0x07));
                capacity_units_seen_[nonpacket_.src] = true;
                if (non_nasa_power_split != NonNasaPowerSplit::Off)
                {
                    const uint8_t level = nonpacket_.commandRaw.data[11 - 4] & 0x07;
                    const float part = level == 0 ? 0.0f : level == 4 ? 9.0f / 16.0f : level == 5 ? 11.0f / 16.0f : 1.0f;
                    PowerSplitUnit &split = power_split_units_[nonpacket_.src];
                    split.capacity = (float)nonpacket_.commandRaw.data[9 - 4] * part;
                    split.capacity_at = millis();
                    // The other levels have not been decoded; use the even-share fallback.
                    split.capacity_seen = level == 0 || level == 3 || level == 4 || level == 5 || level == 7;
                }
            }
            else if (nonpacket_.cmd == NonNasaCommand::Cmd1C)
            {
                const NonNasaCommandRaw &raw = nonpacket_.commandRaw;
                const uint8_t page = raw.data[0];
                if (page == 2)
                {
                    // Filter run time: counts 0.1 h while the unit runs, back to 0 with the filter
                    // reset. At 10000 (1000 h) it stops and the unit shows the filter sign.
                    target->set_custom_sensor(nonpacket_.src, 0x1C29, (float)raw_word(raw, 9) / 10);
                }
                else if (page == 7)
                {
                    // The error codes the unit remembers; 0 for an empty place
                    target->set_custom_sensor(nonpacket_.src, 0x1C75, error_history_code(raw_word(raw, 5)));
                    target->set_custom_sensor(nonpacket_.src, 0x1C77, error_history_code(raw_word(raw, 7)));
                    target->set_custom_sensor(nonpacket_.src, 0x1C79, error_history_code(raw_word(raw, 9)));
                }
                else if (page == 8)
                {
                    target->set_custom_sensor(nonpacket_.src, 0x1C85, error_history_code(raw_word(raw, 5)));
                    target->set_custom_sensor(nonpacket_.src, 0x1C8A, error_history_code(raw_word(raw, 10)));
                }
            }
            else if (nonpacket_.cmd == NonNasaCommand::Cmd16)
            {
                // Gas pipe temperatures at the ports of a multi split, port D first
                const NonNasaCommandRaw &raw = nonpacket_.commandRaw;
                for (uint8_t byte = 4; byte <= 10; byte += 2)
                    publish_port_temperature(target, nonpacket_.src, 0x1600 | byte, raw_word(raw, byte));
            }
            else if (nonpacket_.cmd == NonNasaCommand::Cmd17)
            {
                // Liquid pipe temperatures of ports D, C and B (bytes 6, 8 and 10)
                const NonNasaCommandRaw &raw = nonpacket_.commandRaw;
                for (uint8_t byte = 6; byte <= 10; byte += 2)
                    publish_port_temperature(target, nonpacket_.src, 0x1700 | byte, raw_word(raw, byte));
            }
            else if (nonpacket_.cmd == NonNasaCommand::Cmd18)
            {
                // Liquid pipe temperature of port A
                publish_port_temperature(target, nonpacket_.src, 0x1804, raw_word(nonpacket_.commandRaw, 4));
            }
            else if (nonpacket_.cmd == NonNasaCommand::CmdF1)
            {
                // Expansion valves of ports A to D in steps; a single split uses the first only
                target->set_custom_sensor(nonpacket_.src, 0xF104, (float)nonpacket_.commandF1.outdoor_unit_EEV_A);
                target->set_custom_sensor(nonpacket_.src, 0xF106, (float)nonpacket_.commandF1.outdoor_unit_EEV_B);
                target->set_custom_sensor(nonpacket_.src, 0xF108, (float)nonpacket_.commandF1.outdoor_unit_EEV_C);
                target->set_custom_sensor(nonpacket_.src, 0xF10A, (float)nonpacket_.commandF1.outdoor_unit_EEV_D);
                if (non_nasa_power_split != NonNasaPowerSplit::Off)
                {
                    PowerSplitValves &valves = power_split_valves_[nonpacket_.src];
                    valves.steps[0] = (float)nonpacket_.commandF1.outdoor_unit_EEV_A;
                    valves.steps[1] = (float)nonpacket_.commandF1.outdoor_unit_EEV_B;
                    valves.steps[2] = (float)nonpacket_.commandF1.outdoor_unit_EEV_C;
                    valves.steps[3] = (float)nonpacket_.commandF1.outdoor_unit_EEV_D;
                    valves.at = millis();
                }
            }
            else if (nonpacket_.cmd == NonNasaCommand::CmdF4)
            {
                // DC link voltage of the inverter in 2 V steps, for units whose CmdF3 has none
                auto wanted = voltage_from_cmdf4_.find(nonpacket_.src);
                const uint8_t raw_voltage = nonpacket_.commandRaw.data[6 - 4];
                if (wanted != voltage_from_cmdf4_.end() && wanted->second && raw_voltage > 0)
                {
                    target->set_outdoor_voltage(nonpacket_.src, (float)raw_voltage * 2);
                    note_dc_link(nonpacket_.src, (float)raw_voltage * 2, millis());
                    dc_link_reading(nonpacket_.src, (float)raw_voltage * 2, millis());
                }
            }
            else if (nonpacket_.cmd == NonNasaCommand::CmdC0)
            {
                // CmdC0 comes from the outdoor unit and contains outdoor temperature
                // The temperature is already in Celsius (after subtracting 55 from raw value)
                // Note: No pending control message check needed here since CmdC0 comes from the
                // outdoor unit (typically "c8"), while control messages are sent to indoor units.
                // Outdoor temperature updates are independent status data and should always be processed.
                // Cast to int8_t first to preserve sign (uint8_t wraps negative values), then to float
                float temp = static_cast<float>(static_cast<int8_t>(nonpacket_.commandC0.outdoor_unit_outdoor_temp.to_celsius()));
                target->set_outdoor_temperature(nonpacket_.src, temp);
            }
            else if (nonpacket_.cmd == NonNasaCommand::Cmd8D)
            {
                // Cmd8D comes from the outdoor unit and contains power/energy sensor data
                // Note: No pending control message check needed here since Cmd8D comes from the
                // outdoor unit (typically "c8"), while control messages are sent to indoor units.
                // Outdoor power/energy updates are independent status data and should always be processed.
                // Note: Following NASA protocol approach - publish raw current value, sensor filter will apply.
                // With non_nasa_power_source set to another message, Cmd8D is not a power message
                // for this installation and is left alone. A Cmd8D that holds the state of the indoor
                // unit is no power source either, unless the configuration names Cmd8D.
                const uint32_t now = millis();
                if ((nonpacket_.command8D.holds_power || non_nasa_power_source == NonNasaPowerSource::Cmd8D) &&
                    power_source_active(nonpacket_.src, NonNasaPowerSource::Cmd8D, now))
                {
                    voltage_from_cmdf4_[nonpacket_.src] = false;
                    target->set_outdoor_current(nonpacket_.src, nonpacket_.command8D.inverter_current_a);
                    target->set_outdoor_voltage(nonpacket_.src, nonpacket_.command8D.inverter_voltage_v);
                    publish_power_and_energy(target, nonpacket_.src, nonpacket_.command8D.inverter_power_w, now);
                }
            }
            else if (nonpacket_.cmd == NonNasaCommand::CmdC5)
            {
                // The unit's own energy counter, where it has one
                update_energy_counter(target, nonpacket_.src, nonpacket_.commandC5.energy_steps, millis());
            }
            else if (nonpacket_.cmd == NonNasaCommand::CmdA5)
            {
                // The unit's own input power in W
                const uint32_t now = millis();
                if (power_source_active(nonpacket_.src, NonNasaPowerSource::CmdA5, now))
                    publish_power_and_energy(target, nonpacket_.src, static_cast<float>(nonpacket_.commandA5.input_power_w), now);
            }
            else if (nonpacket_.cmd == NonNasaCommand::CmdF3)
            {
                const uint32_t now = millis();
                const bool active = power_source_active(nonpacket_.src, NonNasaPowerSource::CmdF3, now);
                // Current and voltage come from Cmd8D while that is the power source, else from here
                PowerSources &sources = power_sources_[nonpacket_.src];
                const uint8_t cmd8d = static_cast<uint8_t>(NonNasaPowerSource::Cmd8D);
                const bool cmd8d_reports = (non_nasa_power_source == NonNasaPowerSource::Auto || non_nasa_power_source == NonNasaPowerSource::Cmd8D) &&
                                           sources.seen[cmd8d] && (uint32_t)(now - sources.at[cmd8d]) < POWER_SOURCE_TIMEOUT_MS;
                if (!cmd8d_reports)
                {
                    // The current sensor's default filter (multiply: 0.1) expects the raw value
                    target->set_outdoor_current(nonpacket_.src, nonpacket_.commandF3.inverter_current_a * 10.0f);
                    // DC link voltage of the inverter; units that leave it at 0 (or at a small
                    // number that is no voltage) do not report it here
                    if (nonpacket_.commandF3.inverter_voltage_v >= CMDF3_MIN_VOLTAGE_V)
                        target->set_outdoor_voltage(nonpacket_.src, nonpacket_.commandF3.inverter_voltage_v);
                }
                voltage_from_cmdf4_[nonpacket_.src] = !cmd8d_reports && nonpacket_.commandF3.inverter_voltage_v < CMDF3_MIN_VOLTAGE_V;
                // The DC link voltage tells the mains voltage, whichever message supplies the
                // voltage sensor
                MainsEstimate &seen = mains_seen_[nonpacket_.src];
                seen.current_a = nonpacket_.commandF3.inverter_current_a;
                seen.current_at = now;
                seen.current_seen = true;
                note_dc_link(nonpacket_.src, nonpacket_.commandF3.inverter_voltage_v, now);
                if (non_nasa_mains_voltage_auto)
                {
                    MainsEstimate &estimate = mains_estimates_[nonpacket_.src];
                    estimate.current_a = nonpacket_.commandF3.inverter_current_a;
                    estimate.current_at = now;
                    estimate.current_seen = true;
                    dc_link_reading(nonpacket_.src, nonpacket_.commandF3.inverter_voltage_v, now);
                    if (estimate.voltage_v > 0)
                        target->set_custom_sensor(nonpacket_.src, 0xF3F0,
                            mains_estimate_fresh(estimate, now) ? estimate.voltage_v : NAN);
                }
                // Operating state of the outdoor unit as a number (multi split families)
                target->set_custom_sensor(nonpacket_.src, 0xF306, (float)nonpacket_.commandF3.operating_state);
                // Capacity that all indoor units together ask for, in the unit of Cmd40 byte 9
                target->set_custom_sensor(nonpacket_.src, 0xF305, nonpacket_.commandF3.inverter_total_capacity_requirement_kw * 10.0f);
                if (active)
                {
                    // The decoded power is for the configured voltage; scale it to the one in use
                    const float power_w = nonpacket_.commandF3.inverter_power_w * mains_voltage(nonpacket_.src, now) / non_nasa_mains_voltage;
                    publish_power_and_energy(target, nonpacket_.src, power_w, now);
                }
            }
            else if (nonpacket_.cmd == NonNasaCommand::CmdF0)
            {
                // CmdF0 comes from the outdoor unit and contains error code and status information
                // Note: No pending control message check needed here since CmdF0 comes from the
                // outdoor unit (typically "c8"), while control messages are sent to indoor units.
                // Outdoor error code updates are independent status data and should always be processed.
                int error_code = static_cast<int>(nonpacket_.commandF0.outdoor_unit_error_code);
                if (debug_log_messages && error_code != 0)
                {
                    LOGW("s:%s d:%s CmdF0 outdoor_unit_error_code %d", nonpacket_.src.c_str(), nonpacket_.dst.c_str(), error_code);
                }
                target->set_error_code(nonpacket_.src, error_code);

                target->set_custom_sensor(nonpacket_.src, 0xF005, (float)nonpacket_.commandF0.inverter_order_frequency_hz);
                target->set_custom_sensor(nonpacket_.src, 0xF006, (float)nonpacket_.commandF0.inverter_target_frequency_hz);
                target->set_custom_sensor(nonpacket_.src, 0xF007, (float)nonpacket_.commandF0.inverter_current_frequency_hz);
                target->set_custom_sensor(nonpacket_.src, 0xF004, nonpacket_.commandF0.outdoor_unit_defrost_control ? 1.0f : 0.0f);
                // Speed of the outdoor fan in rpm (the byte counts tens of rpm)
                target->set_custom_sensor(nonpacket_.src, 0xF008, (float)nonpacket_.commandF0.outdoor_unit_bldc_fan);
                // Preserve the historical flag; RPM gets a separate synthetic message number.
                target->set_custom_sensor(nonpacket_.src, 0xF0F0, (float)nonpacket_.commandF0.outdoor_unit_fan_rpm);
                target->set_custom_sensor(nonpacket_.src, 0xF009, nonpacket_.commandF0.outdoor_unit_four_way_valve ? 1.0f : 0.0f);
            }
            else if (nonpacket_.cmd == NonNasaCommand::CmdC6)
            {
                // We have received a request_control message. This is a message outdoor units will
                // send to a registered controller, allowing us to reply with any control commands.
                // Control commands should be sent immediately (per SNET Pro behaviour).
                if (nonpacket_.src == "c8" && nonpacket_.dst == "d0" && nonpacket_.commandC6.control_status == true)
                {
                    if (controller_registered == false)
                    {
                        LOGD("Controller registered");
                        controller_registered = true;
                    }
                    if (indoor_unit_awake)
                    {
                        // We know the outdoor unit is awake due to this request_control message, so we only
                        // need to check that the indoor unit is awake.
                        // send_requests(target);

                        // Schedule TX instead of immediate send (avoid sending inside RX decode path)
                        const uint32_t now = millis();
                        const uint32_t delay = non_nasa_tx_delay_ms; // configurable (default 0)
                        const uint32_t due = now + delay;

                        // If already pending, keep the earliest due time
                        if (!pending_control_tx_ || (int32_t)(due - pending_control_tx_due_ms_) < 0)
                        {
                            pending_control_tx_ = true;
                            pending_control_tx_due_ms_ = due;
                        }
                    }
                }
            }
            else if (nonpacket_.cmd == NonNasaCommand::Cmd54 && nonpacket_.dst == "d0")
            {
                // We have received a control_acknowledgement message. This message will come from an
                // indoor unit in reply to a control message from us, allowing us to confirm the control
                // message was successfully sent. The data portion echoes the data we sent:
                //  - matches the request awaiting acknowledgement: it's acknowledged
                //  - matches an earlier message we sent: a delayed or duplicate acknowledgement for that
                //    message, so it must not remove the current request
                //  - matches nothing we sent: the unit doesn't echo, so accept it for the request awaiting
                //    acknowledgement (as before)
                const uint32_t now = millis();
                NonNasaControlPayload payload{};
                const bool has_payload = nonpacket_.commandRaw.length >= payload.size();
                if (has_payload)
                    std::copy(nonpacket_.commandRaw.data, nonpacket_.commandRaw.data + payload.size(), payload.begin());

                auto acknowledged_item = nonnasa_requests.end();
                for (auto it = nonnasa_requests.begin(); it != nonnasa_requests.end(); ++it)
                {
                    if (it->time_sent > 0 && nonpacket_.src == it->request.dst &&
                        has_payload && request_payload(it->request) == payload)
                    {
                        acknowledged_item = it;
                        break;
                    }
                }

                if (acknowledged_item == nonnasa_requests.end())
                {
                    if (has_payload && recently_sent(nonpacket_.src, payload, now))
                    {
                        LOGD("Cmd54: Ignoring acknowledgement for an earlier control message to %s", nonpacket_.src.c_str());
                    }
                    else
                    {
                        for (auto it = nonnasa_requests.begin(); it != nonnasa_requests.end(); ++it)
                        {
                            if (it->time_sent > 0 && nonpacket_.src == it->request.dst)
                            {
                                acknowledged_item = it;
                                break;
                            }
                        }
                    }
                }

                if (acknowledged_item != nonnasa_requests.end())
                {
                    NonNasaAcknowledgedRequest &acknowledged = acknowledged_requests_[acknowledged_item->request.dst];
                    acknowledged.request = acknowledged_item->request;
                    // The reset is done: a follow-up command built on this request must not repeat it
                    acknowledged.request.filter_reset = false;
                    acknowledged.time = now;
                    acknowledged.cmd20_fields = 0;
                    auto latest = latest_command20s_.find(acknowledged_item->request.dst);
                    acknowledged.has_status_at_ack = latest != latest_command20s_.end();
                    if (acknowledged.has_status_at_ack)
                        acknowledged.status_at_ack = latest->second;
                    nonnasa_requests.erase(acknowledged_item);
                }
            }
            else if (nonpacket_.src == "c8" && nonpacket_.dst == "ad" && (nonpacket_.commandRaw.data[0] & 1) == 1)
            {
                // We have received a broadcast registration request. It isn't necessary to register
                // more than once, however we can use this as a keepalive method. A 30ms delay is added
                // to allow other controllers to register. This mimics SNET Pro behaviour.
                // It's unknown why the first data byte must be odd.
                if (non_nasa_keepalive)
                {
                    const uint32_t now = millis();
                    // rate limit
                    // Wrap-safe elapsed time (unsigned subtraction works across millis() rollover)
                    const uint32_t elapsed_ms = now - last_keepalive_sent_ms_;

                    if (elapsed_ms >= KEEPALIVE_MIN_INTERVAL_MS)
                    {
                        pending_keepalive_ = true;
                        pending_keepalive_due_ms_ = now + KEEPALIVE_DELAY_MS;
                    }
                }
            }
        }

        void NonNasaProtocol::protocol_update(MessageTarget *target)
        {
            // Convert pending requests into B0 control frames for the next request_control poll.
            // B0 frames always carry the complete state, so build on the request already queued for
            // this address if there is one (sent or not), rather than the last Cmd20, which lags
            // behind commands that are still in flight.
            for (const auto &pair : outgoing_queue_)
            {
                const std::string &address = pair.first;
                const ProtocolRequest &request = pair.second;

                const bool changes_state = request.mode || request.power || request.target_temp || request.fan_mode || request.swing_mode;
                bool filter_reset = request.filter_reset && request.filter_reset.value();

                // The reset travels in a control message that carries the whole state. Until the unit
                // has reported its state there is nothing safe to send along with it.
                if (filter_reset && last_command20s_.find(address) == last_command20s_.end())
                {
                    LOGW("Filter reset for %s dropped: the unit has not reported its state yet", address.c_str());
                    filter_reset = false;
                }

                if (!changes_state && !filter_reset)
                    continue;

                NonNasaRequestQueueItem *pending = nullptr;
                for (auto &item : nonnasa_requests)
                {
                    if (item.request.dst == address)
                        pending = &item;
                }

                NonNasaRequest req;
                auto acknowledged = acknowledged_requests_.find(address);
                if (pending != nullptr)
                    req = pending->request;
                else if (acknowledged != acknowledged_requests_.end() &&
                         millis() - acknowledged->second.time < ACKNOWLEDGED_REQUEST_TIMEOUT_MS)
                {
                    req = acknowledged->second.request;
                    auto latest = latest_command20s_.find(address);
                    const uint8_t cmd20_fields = acknowledged->second.cmd20_fields;
                    if (latest != latest_command20s_.end() && cmd20_fields != 0)
                    {
                        const NonNasaCommand20 &status = latest->second;
                        if (cmd20_fields & CONTROL_FIELD_TARGET_TEMP)
                            req.target_temp = status.target_temp;
                        if (cmd20_fields & CONTROL_FIELD_FANSPEED)
                            req.fanspeed = status.fanspeed;
                        if (cmd20_fields & CONTROL_FIELD_MODE)
                            req.mode = status.mode;
                        if (cmd20_fields & CONTROL_FIELD_POWER)
                            req.power = status.power;
                        if (cmd20_fields & CONTROL_FIELD_WIND_DIRECTION)
                            req.wind_direction = status.wind_direction;
                    }
                }
                else
                    req = NonNasaRequest::create(address);

                if (request.mode)
                    req.mode = mode_to_nonnasa_mode(request.mode.value());

                if (request.power)
                    req.power = request.power.value();

                if (request.target_temp)
                    req.target_temp.set_from_celsius(request.target_temp.value());

                if (request.fan_mode)
                    req.fanspeed = fanmode_to_nonnasa_fanspeed(request.fan_mode.value());

                if (request.swing_mode)
                    req.wind_direction = swingmode_to_wind_direction(request.swing_mode.value());

                if (filter_reset)
                    req.filter_reset = true;

                if (pending != nullptr)
                {
                    pending->state_from_unit = pending->state_from_unit && !changes_state;
                    // Replace the pending request with the merged state and (re)send it
                    pending->request = req;
                    pending->time = millis();
                    pending->time_sent = 0;
                    pending->resend_count = 0;
                    continue;
                }

                // Add to the queue with the current time
                NonNasaRequestQueueItem reqItem = NonNasaRequestQueueItem();
                reqItem.request = req;
                reqItem.time = millis();
                reqItem.time_sent = 0;
                reqItem.retry_count = 0;
                reqItem.resend_count = 0;
                reqItem.state_from_unit = filter_reset && !changes_state;

                // Safety check the length of the queue (in case something is spamming control
                // requests we don't want the queue to get too large).
                if (nonnasa_requests.size() < 10)
                {
                    nonnasa_requests.push_back(reqItem);
                }
            }
            outgoing_queue_.clear();

            // non-blocking keepalive send (scheduled from broadcast request).
            // Uses try_send_register_controller() to enforce the shared 10-second rate limit
            // so the keepalive cannot fire back-to-back with an initial registration or wake-up send.
            if (non_nasa_keepalive && pending_keepalive_)
            {
                const uint32_t now = millis();
                if ((int32_t)(now - pending_keepalive_due_ms_) >= 0)
                {
                    if (try_send_register_controller(target))
                    {
                        last_keepalive_sent_ms_ = now;
                    }
                    pending_keepalive_ = false;
                }
            }
            else if (!non_nasa_keepalive)
            {
                pending_keepalive_ = false;
            }

            // Non-NASA scheduled control TX
            if (pending_control_tx_)
            {
                const uint32_t now = millis();
                if ((int32_t)(now - pending_control_tx_due_ms_) >= 0)
                {
                    // Only send if indoor is awake; CmdC6 already implies outdoor is awake
                    if (indoor_unit_awake)
                    {
                        send_requests(target);
                    }
                    pending_control_tx_ = false;
                }
            }

            // If we're not currently registered, keep sending a registration request until it has
            // been confirmed by the outdoor unit. Uses try_send_register_controller() to enforce
            // the shared 10-second rate limit so this path cannot spam the bus.
            if (!controller_registered)
            {
                try_send_register_controller(target);
            }

            // If we have *any* messages in the queue for longer than 15s, assume failure and
            // remove from queue (the AC or UART connection is likely offline).
            const uint32_t now = millis();
            nonnasa_requests.remove_if([&](const NonNasaRequestQueueItem &item)
                                       { return now - item.time > 15000; });

            // If we have any *sent* messages in the queue that haven't received an ack in under 5s,
            // assume they failed and queue for resend on the next request_control message. Retry at
            // most 3 times.
            for (auto &item : nonnasa_requests)
            {
                if (item.time_sent > 0 && item.resend_count < 3 && now - item.time_sent > 4500)
                {
                    item.time_sent = 0; // Resend
                    item.resend_count++;
                }
            }

            // If we have any *unsent* messages in the queue for over 1000ms, it likely means the indoor
            // and/or outdoor unit has gone to sleep due to inactivity. Send a registration request to
            // wake the unit up. Uses try_send_register_controller() to enforce the shared 10-second
            // rate limit, preventing this path from spamming the bus when a command is pending.
            for (auto &item : nonnasa_requests)
            {
                if (item.time_sent == 0 && now - item.time > 1000 && item.resend_count == 0 && item.retry_count == 0)
                {
                    // Both the outdoor and the indoor unit must be awake before we can send a command
                    indoor_unit_awake = false;
                    item.retry_count++;
                    LOGD("Device is likely sleeping, waking...");
                    try_send_register_controller(target);
                    break;
                }
            }

            power_split_expire(target, now);
        }
    } // namespace samsung_ac
} // namespace esphome

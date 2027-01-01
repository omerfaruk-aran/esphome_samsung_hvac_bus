#include "external_room_temperature.h"
#include "esphome/core/log.h"
#include <cstring>
#include <algorithm>

namespace esphome
{
namespace samsung_ac
{
    static const char *const EXTERNAL_TEMP_TAG = "samsung_ac.external_temp";
    static constexpr uint32_t QUEUE_TIMEOUT = 5000;
    static constexpr uint32_t OPERATING_STATE_TIMEOUT = 300000;
    static constexpr int16_t RELEASE_VALUE = 0x7FFF;

    ExternalRoomTemperature::ExternalRoomTemperature(MessageTarget *target, std::string address, std::string source)
        : target_(target), address_(std::move(address)), source_(std::move(source)) {}

    const char *ExternalRoomTemperature::phase_name(ExternalTemperaturePhase phase)
    {
        switch (phase)
        {
            case ExternalTemperaturePhase::Disabled: return "disabled";
            case ExternalTemperaturePhase::AwaitSample: return "awaiting_new_sample";
            case ExternalTemperaturePhase::Ready: return "ready";
            case ExternalTemperaturePhase::Queued: return "queued";
            case ExternalTemperaturePhase::AwaitEcho: return "awaiting_echo";
            case ExternalTemperaturePhase::AwaitReport: return "awaiting_report";
            case ExternalTemperaturePhase::Following: return "reported_match";
            case ExternalTemperaturePhase::FollowingExternal: return "external_reported_match";
            case ExternalTemperaturePhase::Fault: return "fault";
        }
        return "unknown";
    }

    std::string ExternalRoomTemperature::status_text() const
    {
        std::string value = std::string(phase_name(state_.phase)) + ":" + state_.reason;
        if (options.release_on_stop)
            value += std::string(";release=") + state_.release_status;
        value += std::string(";last_verification=") + (session_verified_ ?
            (options.verify_reported_4203 ? "external_reported_match" : "reported_match") : "none");
        return value;
    }

    bool ExternalRoomTemperature::valid_address(const std::string &address, uint8_t klass)
    {
        if (address.size() != 8 || address[2] != '.' || address[5] != '.')
            return false;
        for (unsigned i : {0, 1, 3, 4, 6, 7})
        {
            const char c = address[i];
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
                return false;
        }
        auto parsed = Address::parse(address);
        return static_cast<uint8_t>(parsed.klass) == klass && parsed.channel != 0xFF && parsed.address != 0xFF;
    }

    void ExternalRoomTemperature::begin()
    {
        if (begun_)
            return;
        begun_ = true;
        const auto &o = options;
        config_valid_ = valid_address(address_, 0x20) && valid_address(source_, 0x50) &&
            Address::get_my_address().to_string() == "80.ff.00" &&
            (!o.release_retry || o.release_on_stop) &&
            (!o.verify_reported_4203 || o.acknowledge_unverified_control) &&
            o.update_interval >= 30000 && o.update_interval <= 300000 &&
            o.max_age >= o.update_interval && o.max_age <= 7200000 &&
            o.observe_for >= 30000 && o.observe_for <= 300000 &&
            o.response_timeout >= 1000 && o.response_timeout <= 10000 &&
            o.verification_timeout >= 45000 && o.verification_timeout <= 300000 &&
            std::isfinite(o.minimum) && std::isfinite(o.maximum) && o.minimum >= -20 && o.maximum <= 60 &&
            o.minimum < o.maximum && std::isfinite(o.max_step) && o.max_step >= 0.1f && o.max_step <= 20 &&
            std::isfinite(o.tolerance) && o.tolerance >= 0.1f && o.tolerance <= 2;
        if (!config_valid_)
        {
            fault("invalid_configuration");
            return;
        }
        address_ = Address::parse(address_).to_string();
        source_ = Address::parse(source_).to_string();
        if (options.release_on_stop) state_.release_status = "not_attempted";
        if (o.verify_reported_4203)
            ESP_LOGW(EXTERNAL_TEMP_TAG, "device=%s experimental_verify_reported_4203=1 control_loop=unverified physical_supervision_required=1", address_.c_str());
        if (o.max_age > 600000)
            ESP_LOGW(EXTERNAL_TEMP_TAG, "device=%s max_age exceeds 10 minutes; a lost source can leave a stale value active longer. Genuine source events are required.", address_.c_str());
        ESP_LOGI(EXTERNAL_TEMP_TAG, "device=%s event=start enabled=0 source=%s fallback=unverified supervised_only=1",
                 address_.c_str(), source_.c_str());
        notify();
    }

    bool ExternalRoomTemperature::valid_temperature(float value) const
    {
        if (!std::isfinite(value) || value < options.minimum || value > options.maximum)
            return false;
        const long encoded = std::lround(value * 10.0f);
        // 0xFFFF is ambiguous with an unsupported Variable response; never send that sentinel.
        return encoded != -1 && encoded / 10.0f >= options.minimum && encoded / 10.0f <= options.maximum;
    }

    bool ExternalRoomTemperature::fresh() const
    {
        return have_sample_ && sample_valid_ && target_->get_miliseconds() - state_.received_at <= options.max_age;
    }

    void ExternalRoomTemperature::notify()
    {
        state_.fresh = fresh();
        if (on_change)
            on_change(state_);
    }

    void ExternalRoomTemperature::transition(ExternalTemperaturePhase phase, const char *reason, bool important)
    {
        if (state_.phase == phase && std::strcmp(state_.reason, reason) == 0)
            return;
        state_.phase = phase;
        state_.reason = reason;
        if (important)
        {
            ESP_LOGI(EXTERNAL_TEMP_TAG, "device=%s ms=%lu state=%s reason=%s enabled=%d fallback=unverified tx=%lu failures=%lu",
                     address_.c_str(), static_cast<unsigned long>(target_->get_miliseconds()), phase_name(phase), reason,
                     state_.enabled, static_cast<unsigned long>(state_.transmissions), static_cast<unsigned long>(state_.failures));
        }
        else if (options.debug)
        {
            ESP_LOGD(EXTERNAL_TEMP_TAG, "device=%s ms=%lu state=%s reason=%s retry=0 control_loop=unverified",
                     address_.c_str(), static_cast<unsigned long>(target_->get_miliseconds()), phase_name(phase), reason);
        }
        notify();
    }

    void ExternalRoomTemperature::fault(const char *reason)
    {
        if (state_.phase == ExternalTemperaturePhase::Fault && std::strcmp(state_.reason, reason) == 0)
            return;
        ++generation_;
        state_.enabled = false;
        session_verified_ = false;
        state_.reported_match = false;
        state_.external_reported_match = false;
        ++state_.failures;
        ESP_LOGW(EXTERNAL_TEMP_TAG, "device=%s event=fault reason=%s last_sent=%.1f fallback=unverified latched_possible=1 manual_rearm=required",
                 address_.c_str(), reason, state_.transmitted);
        request_release();
        transition(ExternalTemperaturePhase::Fault, reason, true);
    }

    void ExternalRoomTemperature::receive_sample(float value)
    {
        begin();
        const bool changed = !have_sample_ || !std::isfinite(value) || value != state_.input;
        have_sample_ = true;
        state_.received_at = target_->get_miliseconds();
        ++sample_revision_;
        state_.input = value;
        sample_valid_ = config_valid_ && valid_temperature(value);
        const bool implausible = sample_valid_ && std::isfinite(state_.last_accepted) &&
            std::fabs(value - state_.last_accepted) > options.max_step;
        if (implausible)
            sample_valid_ = false;
        if (sample_valid_)
            state_.last_accepted = value;
        if (options.debug && changed)
        {
            ESP_LOGD(EXTERNAL_TEMP_TAG, "device=%s ms=%lu event=input value=%.2f valid=%d age_ms=0 last_accepted=%.2f reason=%s",
                     address_.c_str(), static_cast<unsigned long>(state_.received_at), value, sample_valid_, state_.last_accepted,
                     sample_valid_ ? "measurement_received" : (implausible ? "implausible_step" : "invalid_measurement"));
        }
        if (!sample_valid_ && state_.enabled)
            fault(implausible ? "implausible_step" : "invalid_measurement");
        else
            notify();
    }

    const char *ExternalRoomTemperature::unsafe_reason() const
    {
        if (!config_valid_) return "invalid_configuration";
        if (conflict_) return "controller_conflict";
        if (!target_->is_bus_ready()) return "bus_not_ready";
        if (!observing_ || target_->get_miliseconds() - observe_started_ < options.observe_for) return "observing";
        if (!fresh()) return have_sample_ && sample_valid_ ? "sensor_stale" : "missing_valid_sensor";
        if (!state_.power.has_value() || state_.mode == Mode::Unknown) return "operating_state_unknown";
        if (!state_.power.value()) return "unit_off";
        if (state_.mode != Mode::Cool && state_.mode != Mode::Heat) return "unsupported_mode";
        if (target_->get_miliseconds() - mode_at_ > OPERATING_STATE_TIMEOUT ||
            target_->get_miliseconds() - power_at_ > OPERATING_STATE_TIMEOUT) return "operating_state_stale";
        return nullptr;
    }

    bool ExternalRoomTemperature::enable(bool value)
    {
        begin();
        if (!value)
        {
            ++generation_;
            state_.enabled = false;
            session_verified_ = false;
            state_.reported_match = false;
            state_.external_reported_match = false;
            request_release();
            transition(ExternalTemperaturePhase::Disabled, "manual_disable_fallback_unverified", true);
            return false;
        }
        if (state_.enabled)
            return true;
        if (release_pending_ || release_awaiting_response_)
            return false; // Never let a new write race the pending release.
        if (const char *reason = unsafe_reason())
        {
            if (conflict_ || !config_valid_)
                fault(reason);
            else
                transition(ExternalTemperaturePhase::Disabled, reason, true);
            return false;
        }
        ++generation_;
        arm_revision_ = sample_revision_;
        session_verified_ = false;
        echo_seen_ = false;
        post_tx_report_ = false;
        post_echo_external_report_ = false;
        state_.reported_match = false;
        state_.external_reported_match = false;
        state_.enabled = true;
        // A startup or reconnect snapshot alone cannot trigger a write.
        transition(ExternalTemperaturePhase::AwaitSample, "manual_enable_requires_new_sample", true);
        return state_.enabled;
    }

    void ExternalRoomTemperature::update()
    {
        begin();
        const uint32_t now = target_->get_miliseconds();
        if (!target_->is_bus_ready())
            observing_ = false;
        else if (!observing_)
        {
            observing_ = true;
            observe_started_ = now;
        }
        if (state_.fresh != fresh())
        {
            if (options.debug)
            {
                ESP_LOGD(EXTERNAL_TEMP_TAG, "device=%s event=freshness fresh=%d age_ms=%lu",
                         address_.c_str(), fresh(), static_cast<unsigned long>(now - state_.received_at));
            }
            notify();
        }
        if (!state_.enabled)
        {
            advance_release(now);
            service_release();
            return;
        }
        if (const char *reason = unsafe_reason())
        {
            fault(reason);
            return;
        }
        if (state_.phase == ExternalTemperaturePhase::Queued && now - queued_at_ >= QUEUE_TIMEOUT)
            fault("queue_timeout");
        else if (state_.phase == ExternalTemperaturePhase::AwaitEcho && now - state_.sent_at >= options.response_timeout)
            fault("response_timeout");
        else if (state_.phase == ExternalTemperaturePhase::AwaitReport && now - state_.sent_at >= options.verification_timeout)
            fault(options.verify_reported_4203 ? "external_report_not_following" : "reported_temperature_not_following");
        else if (state_.phase == ExternalTemperaturePhase::AwaitSample && sample_revision_ != arm_revision_)
            transition(ExternalTemperaturePhase::Ready, "new_measurement");

        if (state_.enabled && (state_.phase == ExternalTemperaturePhase::Ready || state_.phase == ExternalTemperaturePhase::Following ||
                               state_.phase == ExternalTemperaturePhase::FollowingExternal) &&
            (!state_.transmissions || now - state_.sent_at >= options.update_interval))
            queue_write();
    }

    void ExternalRoomTemperature::queue_write()
    {
        auto packet = Packet::create(Address::parse(address_), DataType::Write, MessageNumber::VAR_in_temp_external_f,
                                     static_cast<int16_t>(std::lround(state_.last_accepted * 10.0f)));
        packet.sa = Address::parse(source_); // Per packet: never change the normal JIGTester source.
        encoded_ = static_cast<int16_t>(packet.messages[0].value);
        packet_number_ = packet.command.packetNumber;
        frame_ = packet.encode();
        queued_at_ = target_->get_miliseconds();
        const uint32_t generation = ++generation_;
        transition(ExternalTemperaturePhase::Queued, "write_scheduled");
        if (generation != generation_ || !state_.enabled)
            return;
        const bool accepted = target_->publish_data_once_guarded(packet_number_, std::vector<uint8_t>(frame_),
            [this, generation]() { return can_send(generation); }, [this, generation]() { sent(generation); });
        if (!accepted && generation == generation_ && state_.enabled)
            fault("queue_full_or_transport_unsupported");
    }

    bool ExternalRoomTemperature::can_send(uint32_t generation)
    {
        if (generation != generation_ || !state_.enabled || state_.phase != ExternalTemperaturePhase::Queued)
            return false;
        if (const char *reason = unsafe_reason())
        {
            fault(reason);
            return false;
        }
        if (target_->get_miliseconds() - queued_at_ >= QUEUE_TIMEOUT)
        {
            fault("queue_timeout");
            return false;
        }
        if (std::lround(state_.last_accepted * 10.0f) != encoded_)
        {
            transition(ExternalTemperaturePhase::Ready, "queued_sample_superseded");
            return false;
        }
        return true;
    }

    void ExternalRoomTemperature::sent(uint32_t generation)
    {
        if (generation != generation_ || !state_.enabled || state_.phase != ExternalTemperaturePhase::Queued)
            return;
        state_.sent_at = target_->get_miliseconds();
        last_sent_packet_number_ = packet_number_;
        last_sent_encoded_ = encoded_;
        state_.transmitted = encoded_ / 10.0f;
        ++state_.transmissions;
        release_needed_ = true;
        if (options.release_on_stop) state_.release_status = "latched_possible";
        echo_seen_ = false;
        post_tx_report_ = false;
        post_echo_external_report_ = false;
        state_.reported_match = false;
        state_.external_reported_match = false;
        if (options.debug)
        {
            ESP_LOGD(EXTERNAL_TEMP_TAG, "device=%s ms=%lu event=sent source=%s class=50 type=Write msg=4203 encoded=%d value=%.1f pn=%u age_ms=%lu retry=0",
                     address_.c_str(), static_cast<unsigned long>(state_.sent_at), source_.c_str(), encoded_,
                     state_.transmitted, packet_number_, static_cast<unsigned long>(state_.sent_at - state_.received_at));
        }
        if (options.debug_raw)
        {
            ESP_LOGVV(EXTERNAL_TEMP_TAG, "device=%s TX=%s", address_.c_str(), bytes_to_hex(frame_).c_str());
        }
        transition(ExternalTemperaturePhase::AwaitEcho, "write_sent_no_acceptance_yet");
    }

    void ExternalRoomTemperature::request_release()
    {
        if (!options.release_on_stop || !release_needed_ || release_pending_)
            return;
        // A new release budget requires an actual measurement in this boot.
        release_needed_ = false;
        release_attempts_ = 0;
        release_ack_seen_ = false;
        if (!config_valid_ || conflict_ || !target_->is_bus_ready())
        {
            finish_release("blocked_unverified");
            return;
        }
        release_pending_ = true;
        release_queued_ = false;
        ++release_generation_;
        release_requested_at_ = target_->get_miliseconds();
        state_.release_status = "pending";
    }

    void ExternalRoomTemperature::set_release_status(const char *status)
    {
        state_.release_status = status;
        ESP_LOGW(EXTERNAL_TEMP_TAG, "device=%s event=release status=%s attempts=%u fallback=unverified",
                 address_.c_str(), status, static_cast<unsigned>(release_attempts_));
        notify();
    }

    void ExternalRoomTemperature::finish_release(const char *status)
    {
        release_pending_ = false;
        release_queued_ = false;
        release_awaiting_response_ = false;
        ++release_generation_;
        set_release_status(status);
    }

    void ExternalRoomTemperature::advance_release(uint32_t now)
    {
        if (!release_awaiting_response_ && !release_pending_)
            return;
        if (conflict_ || !config_valid_ || !target_->is_bus_ready())
        {
            finish_release("blocked_unverified");
            return;
        }
        if (release_pending_ && now - release_requested_at_ >= QUEUE_TIMEOUT)
        {
            finish_release("timeout_unverified");
            return;
        }
        if (!release_awaiting_response_ || now - release_sent_at_ < options.response_timeout)
            return;
        // Only a completely unanswered first transmission is eligible. An ACK is
        // not restoration evidence, but is enough to suppress duplicate writes.
        if (!options.release_retry || release_attempts_ != 1 || release_ack_seen_ ||
            now - release_sent_at_ >= options.response_timeout + QUEUE_TIMEOUT)
        {
            finish_release("no_response_unverified");
            return;
        }
        release_awaiting_response_ = false;
        release_pending_ = true;
        release_queued_ = false;
        ++release_generation_;
        // Bound the retry queue window from the original deadline, not a delayed loop.
        release_requested_at_ = release_sent_at_ + options.response_timeout;
        set_release_status("retry_pending");
    }

    void ExternalRoomTemperature::service_release()
    {
        if (!release_pending_)
            return;
        // Temperature freshness and operating mode are intentionally not release gates:
        // losing the external sensor or switching the unit off is precisely why we release.
        if (conflict_ || !config_valid_ || !target_->is_bus_ready())
        {
            finish_release("blocked_unverified");
            return;
        }
        if (target_->get_miliseconds() - release_requested_at_ >= QUEUE_TIMEOUT)
        {
            finish_release("timeout_unverified");
            return;
        }
        if (release_queued_)
            return;
        auto packet = Packet::create(Address::parse(address_), DataType::Write,
                                     MessageNumber::VAR_in_temp_external_f, RELEASE_VALUE);
        packet.sa = Address::parse(source_);
        const uint8_t packet_number = packet.command.packetNumber;
        const uint32_t ticket = release_generation_;
        release_queued_ = true;
        const bool accepted = target_->publish_data_once_guarded(packet_number, packet.encode(),
            [this, ticket]() {
                if (!release_pending_ || ticket != release_generation_ || state_.enabled)
                    return false;
                if (conflict_ || !config_valid_ || !target_->is_bus_ready())
                {
                    finish_release("blocked_unverified");
                    return false;
                }
                if (target_->get_miliseconds() - release_requested_at_ >= QUEUE_TIMEOUT)
                {
                    finish_release("timeout_unverified");
                    return false;
                }
                return true;
            },
            [this, ticket, packet_number]() {
                if (!release_pending_ || ticket != release_generation_)
                    return;
                release_sent_ = true;
                release_awaiting_response_ = true;
                release_pending_ = false;
                release_queued_ = false;
                ++release_generation_;
                release_packet_number_ = packet_number;
                release_sent_at_ = target_->get_miliseconds();
                release_ack_seen_ = false;
                if (++release_attempts_ == 1)
                {
                    first_release_packet_number_ = packet_number;
                    first_release_sent_at_ = release_sent_at_;
                }
                // TX, ACK or a normal report cannot establish physical sensor restoration.
                set_release_status("sent_unverified");
            });
        if (!accepted && release_pending_ && ticket == release_generation_)
            finish_release("queue_rejected_unverified");
    }

    bool ExternalRoomTemperature::owns_loopback(Packet &packet) const
    {
        if (packet.sa.to_string() != source_ || packet.da.to_string() != address_ ||
            packet.command.dataType != DataType::Write || packet.command.packetType != PacketType::Normal ||
            !packet.command.packetInformation || packet.command.protocolVersion != 2 || packet.command.retryCount != 0 ||
            packet.messages.size() != 1 || packet.messages[0].messageNumber != MessageNumber::VAR_in_temp_external_f)
            return false;
        const uint32_t now = target_->get_miliseconds();
        const int16_t encoded = static_cast<int16_t>(packet.messages[0].value);
        return (state_.transmissions && now - state_.sent_at <= QUEUE_TIMEOUT &&
                packet.command.packetNumber == last_sent_packet_number_ && encoded == last_sent_encoded_) ||
               (release_sent_ && encoded == RELEASE_VALUE &&
                ((now - release_sent_at_ <= QUEUE_TIMEOUT && packet.command.packetNumber == release_packet_number_) ||
                 (release_attempts_ == 2 && now - first_release_sent_at_ <= QUEUE_TIMEOUT &&
                  packet.command.packetNumber == first_release_packet_number_)));
    }

    void ExternalRoomTemperature::compare_report()
    {
        if (!state_.enabled || (!post_tx_report_ && !post_echo_external_report_))
            return;
        if (const char *reason = unsafe_reason())
        {
            fault(reason);
            return;
        }
        const bool alternative = options.verify_reported_4203;
        const uint32_t elapsed = target_->get_miliseconds() - state_.sent_at;
        if ((state_.phase == ExternalTemperaturePhase::AwaitEcho && elapsed >= options.response_timeout) ||
            (state_.phase == ExternalTemperaturePhase::AwaitReport && elapsed >= options.verification_timeout))
        {
            fault(state_.phase == ExternalTemperaturePhase::AwaitEcho ? "response_timeout" :
                  alternative ? "external_report_not_following" : "reported_temperature_not_following");
            return;
        }
        const float difference = state_.reported - state_.transmitted;
        const float external_difference = state_.external_reported - state_.transmitted;
        const bool previous_external_match = state_.external_reported_match;
        // The 4204 diagnostic retains its original meaning in both modes.
        state_.reported_match = post_tx_report_ && std::fabs(difference) <= options.tolerance;
        state_.external_reported_match = post_echo_external_report_ && std::fabs(external_difference) <= options.tolerance;
        if (options.debug)
        {
            ESP_LOGD(EXTERNAL_TEMP_TAG, "device=%s requested=%.1f reported=%.1f difference=%.1f reported_4203=%.1f external_difference=%.1f external_match=%d echo_correlated=%d mode=%d power=%d control_loop=unverified",
                     address_.c_str(), state_.transmitted, state_.reported, difference, state_.external_reported,
                     external_difference, state_.external_reported_match, echo_seen_,
                     static_cast<int>(state_.mode), state_.power.value_or(false));
        }
        if (alternative)
        {
            // Do not let a divergent report race a refresh already waiting in the UART queue.
            if ((state_.phase == ExternalTemperaturePhase::FollowingExternal ||
                 (state_.phase == ExternalTemperaturePhase::Queued && previous_external_match)) &&
                !state_.external_reported_match)
                fault("external_report_diverged");
            else if (state_.phase == ExternalTemperaturePhase::AwaitReport && echo_seen_ &&
                     state_.external_reported_match && post_tx_report_)
            {
                state_.verified_at = target_->get_miliseconds();
                session_verified_ = true;
                transition(ExternalTemperaturePhase::FollowingExternal, "echo_and_external_report_match_control_unverified");
            }
        }
        else if (state_.phase == ExternalTemperaturePhase::Following && !state_.reported_match)
            fault("reported_temperature_diverged");
        else if (echo_seen_ && state_.reported_match &&
                 (state_.phase == ExternalTemperaturePhase::AwaitEcho || state_.phase == ExternalTemperaturePhase::AwaitReport))
        {
            state_.verified_at = target_->get_miliseconds();
            session_verified_ = true;
            transition(ExternalTemperaturePhase::Following, "echo_and_report_match_not_control_proof");
        }
    }

    void ExternalRoomTemperature::observe(Packet &packet, bool own_echo)
    {
        begin();
        const auto source = packet.sa.to_string();
        const auto dest = packet.da.to_string();
        if (!own_echo && (packet.sa.klass == AddressClass::WiredRemote || packet.sa.klass == AddressClass::WiFiKit))
        {
            if (!conflict_)
            {
                conflict_ = true;
                ESP_LOGW(EXTERNAL_TEMP_TAG, "device=%s event=controller_observed source=%s reason=controller_conflict restart_after_manual_review=required",
                         address_.c_str(), source.c_str());
                fault("controller_conflict");
                advance_release(target_->get_miliseconds());
            }
            return;
        }
        if (source != address_)
            return;
        if (packet.command.packetType != PacketType::Normal || !packet.command.packetInformation ||
            packet.command.protocolVersion != 2)
            return;
        const uint32_t now = target_->get_miliseconds();
        const auto type = packet.command.dataType;
        if (options.debug_raw)
        {
            auto copy = packet;
            ESP_LOGVV(EXTERNAL_TEMP_TAG, "device=%s RX_validated=%s", address_.c_str(), bytes_to_hex(copy.encode()).c_str());
        }
        // A release Response can echo the previous external value, not the marker.
        // A late reply to the first attempt can cancel a queued retry, but only
        // within the bounded queue window and before the retry is actually sent.
        if (!state_.enabled)
            advance_release(now);
        bool release_correlated = false;
        const bool retry_queued = release_pending_ && release_attempts_ == 1;
        if ((release_awaiting_response_ || retry_queued) && !state_.enabled && dest == source_ &&
            packet.command.packetNumber == release_packet_number_)
        {
            if (type == DataType::Nack)
            {
                release_correlated = true;
                finish_release("nack_unverified");
            }
            else if (type == DataType::Response &&
                     std::any_of(packet.messages.begin(), packet.messages.end(), [](const MessageSet &m) {
                         return m.messageNumber == MessageNumber::VAR_in_temp_external_f && m.type == MessageSetType::Variable;
                     }))
            {
                release_correlated = true;
                finish_release("response_received_unverified");
            }
            else if (type == DataType::Ack)
            {
                release_correlated = true;
                release_ack_seen_ = true;
                if (retry_queued)
                    finish_release("no_response_unverified");
            }
        }
        const bool correlated = state_.enabled && dest == source_ && packet.command.packetNumber == packet_number_ &&
            (state_.phase == ExternalTemperaturePhase::AwaitEcho || state_.phase == ExternalTemperaturePhase::AwaitReport);
        const bool relevant = std::any_of(packet.messages.begin(), packet.messages.end(), [](const MessageSet &m) {
            return m.messageNumber == MessageNumber::VAR_in_temp_external_f || m.messageNumber == MessageNumber::VAR_in_temp_room_f;
        });
        if (options.debug && (correlated || release_correlated || relevant))
        {
            ESP_LOGD(EXTERNAL_TEMP_TAG, "device=%s ms=%lu event=rx source=%s dest=%s type=%u pn=%u correlated=%d release_correlated=%d",
                     address_.c_str(), static_cast<unsigned long>(now), source.c_str(), dest.c_str(),
                     static_cast<unsigned>(type), packet.command.packetNumber, correlated, release_correlated);
        }
        if (correlated && type == DataType::Nack)
        {
            fault("nack");
            return;
        }
        // ACK cannot satisfy the response deadline or establish sensor selection.
        if (type != DataType::Notification && type != DataType::Response)
            return;
        // Apply all operating fields before temperature evidence, regardless of their wire order.
        for (unsigned stage = 0; stage < 2; ++stage)
        for (const auto &message : packet.messages)
        {
            const bool operating = message.messageNumber == MessageNumber::ENUM_in_operation_power ||
                                   message.messageNumber == MessageNumber::ENUM_in_operation_mode;
            if (operating != (stage == 0))
                continue;
            if (options.debug && (message.messageNumber == MessageNumber::VAR_in_temp_external_f ||
                                 message.messageNumber == MessageNumber::VAR_in_temp_room_f))
            {
                ESP_LOGD(EXTERNAL_TEMP_TAG, "device=%s event=rx_value msg=%04x encoded=%ld correlated=%d release_correlated=%d",
                         address_.c_str(), static_cast<unsigned>(message.messageNumber), message.value, correlated, release_correlated);
            }
            if (type == DataType::Notification)
            {
                if (message.messageNumber == MessageNumber::ENUM_in_operation_power)
                {
                    if (message.value != 0 && message.value != 1)
                    {
                        state_.power.reset();
                        if (state_.enabled) fault("invalid_power_report");
                        continue;
                    }
                    if (options.debug && (!state_.power.has_value() || state_.power.value() != (message.value == 1)))
                    {
                        ESP_LOGD(EXTERNAL_TEMP_TAG, "device=%s event=operating_power value=%ld", address_.c_str(), message.value);
                    }
                    state_.power = message.value == 1;
                    power_at_ = now;
                    if (state_.enabled && !state_.power.value()) fault("unit_off");
                }
                else if (message.messageNumber == MessageNumber::ENUM_in_operation_mode)
                {
                    if (message.value < 0 || message.value > 4)
                    {
                        state_.mode = Mode::Unknown;
                        if (state_.enabled) fault("invalid_mode_report");
                        continue;
                    }
                    const Mode next = static_cast<Mode>(message.value);
                    if (options.debug && state_.mode != next)
                    {
                        ESP_LOGD(EXTERNAL_TEMP_TAG, "device=%s event=operating_mode value=%ld", address_.c_str(), message.value);
                    }
                    if (state_.enabled && state_.mode != next) fault("mode_changed");
                    state_.mode = next;
                    mode_at_ = now;
                }
                else if (message.messageNumber == MessageNumber::ENUM_in_state_thermo)
                {
                    state_.thermo_demand = message.value == 0 || message.value == 1 ? static_cast<float>(message.value) : NAN;
                    if (options.debug)
                        ESP_LOGD(EXTERNAL_TEMP_TAG, "device=%s event=thermo_demand value=%.0f control_loop=unverified",
                                 address_.c_str(), state_.thermo_demand);
                }
                else if (message.messageNumber == MessageNumber::VAR_in_temp_external_f)
                {
                    const float value = static_cast<int16_t>(message.value) / 10.0f;
                    if (message.type != MessageSetType::Variable || !valid_temperature(value))
                    {
                        state_.external_reported = NAN;
                        state_.external_reported_match = false;
                        if (state_.enabled && options.verify_reported_4203) fault("invalid_external_report");
                        continue;
                    }
                    state_.external_reported = value;
                    if (state_.enabled && echo_seen_ &&
                        (state_.phase == ExternalTemperaturePhase::AwaitReport ||
                         state_.phase == ExternalTemperaturePhase::Following ||
                         state_.phase == ExternalTemperaturePhase::FollowingExternal ||
                         (state_.phase == ExternalTemperaturePhase::Queued && post_echo_external_report_)))
                        post_echo_external_report_ = true;
                    // In strict mode this is only a diagnostic; do not use it to advance the gate.
                    if (!options.verify_reported_4203 && state_.enabled && post_echo_external_report_)
                        state_.external_reported_match = std::fabs(value - state_.transmitted) <= options.tolerance;
                }
                else if (message.messageNumber == MessageNumber::VAR_in_temp_room_f)
                {
                    const float value = static_cast<int16_t>(message.value) / 10.0f;
                    if (static_cast<uint16_t>(message.value) == 0xFFFF || !valid_temperature(value))
                    {
                        if (state_.enabled) fault("invalid_reported_temperature");
                        continue;
                    }
                    state_.reported = value;
                    if (state_.phase == ExternalTemperaturePhase::AwaitEcho || state_.phase == ExternalTemperaturePhase::AwaitReport ||
                        state_.phase == ExternalTemperaturePhase::Following || state_.phase == ExternalTemperaturePhase::FollowingExternal)
                        post_tx_report_ = true;
                    if (!options.verify_reported_4203) compare_report();
                }
            }
            else if (correlated && state_.phase == ExternalTemperaturePhase::AwaitEcho &&
                     message.messageNumber == MessageNumber::VAR_in_temp_external_f && message.type == MessageSetType::Variable)
            {
                if (now - state_.sent_at >= options.response_timeout)
                {
                    fault("response_timeout");
                    return;
                }
                if (static_cast<int16_t>(message.value) != encoded_)
                {
                    fault("echo_mismatch_or_unsupported");
                    return;
                }
                echo_seen_ = true;
                transition(ExternalTemperaturePhase::AwaitReport, "echo_received_control_unverified");
                compare_report();
            }
        }
        if (options.verify_reported_4203 && type == DataType::Notification && relevant)
            compare_report();
        notify();
    }
}
}

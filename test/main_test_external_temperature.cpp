#include "test_stuff.h"
#include "../components/samsung_ac/external_room_temperature.h"
#include <limits>
#include <algorithm>
#include <fstream>
#include <sstream>
#include "esphome/core/log.h"

class ExternalTarget : public DebugTarget
{
public:
    uint32_t now = 0;
    bool ready = true;
    bool full = false;
    struct Pending { vector<uint8_t> bytes; function<bool()> guard; function<void()> sent; };
    vector<Pending> pending;
    vector<Packet> sent;
    uint32_t get_miliseconds() override { return now; }
    bool is_bus_ready() override { return ready; }
    bool publish_data_once_guarded(uint8_t, vector<uint8_t> &&bytes, function<bool()> guard, function<void()> callback) override
    {
        if (full) return false;
        pending.push_back({std::move(bytes), std::move(guard), std::move(callback)});
        return true;
    }
    void deliver()
    {
        assert(!pending.empty());
        auto item = std::move(pending.front());
        pending.erase(pending.begin());
        if (!item.guard()) return;
        Packet packet;
        assert(packet.decode(item.bytes).type == DecodeResultType::Processed);
        sent.push_back(packet);
        item.sent();
    }
};

static Packet message(const string &source, MessageNumber number, int value, DataType type = DataType::Notification)
{
    auto p = Packet::create(Address::parse("b0.ff.ff"), type, number, value);
    p.sa = Address::parse(source);
    return p;
}

// All model input uses the real CRC-checked decoder, without scanning arbitrary byte offsets.
static void observe(ExternalRoomTemperature &model, Packet p, bool own = false)
{
    auto bytes = p.encode();
    Packet decoded;
    assert(decoded.decode(bytes).type == DecodeResultType::Processed);
    model.observe(decoded, own);
}

struct Fixture
{
    ExternalTarget target;
    ExternalRoomTemperature model;
    explicit Fixture(uint32_t start = 0, Mode mode = Mode::Cool, bool release = false,
                     bool retry = false, const string &address = "20.00.01", bool alternative = false)
        : model(&target, address, "50.00.00")
    {
        target.now = start;
        model.options.observe_for = 30000;
        model.options.release_on_stop = release;
        model.options.release_retry = retry;
        model.options.verify_reported_4203 = alternative;
        model.options.acknowledge_unverified_control = alternative;
        model.begin();
        model.update();
        target.now += 30000;
        status(mode);
        model.receive_sample(20.0f);
        model.update();
    }
    void status(Mode mode = Mode::Cool)
    {
        observe(model, message(model.address(), MessageNumber::ENUM_in_operation_power, 1));
        observe(model, message(model.address(), MessageNumber::ENUM_in_operation_mode, static_cast<int>(mode)));
    }
    void arm(float value = 20.0f)
    {
        assert(model.enable(true));
        model.receive_sample(value);
        model.update();
        assert(target.pending.size() == 1);
    }
    Packet send(float value = 20.0f)
    {
        arm(value);
        target.deliver();
        assert(target.sent.size() == 1);
        return target.sent.back();
    }
    Packet response(DataType type = DataType::Response)
    {
        assert(!target.sent.empty());
        auto p = target.sent.back();
        std::swap(p.sa, p.da);
        p.command.dataType = type;
        if (type == DataType::Ack || type == DataType::Nack) p.messages.clear();
        return p;
    }
    void echo() { observe(model, response()); }
    void report(int tenths = 200) { observe(model, message(model.address(), MessageNumber::VAR_in_temp_room_f, tenths)); }
    void external_report(int tenths = 200) { observe(model, message(model.address(), MessageNumber::VAR_in_temp_external_f, tenths)); }
    void reason(const char *expected)
    {
        assert(!model.state().enabled);
        assert(string(model.state().reason) == expected);
        assert(!model.state().reported_match && !model.state().external_reported_match);
    }
};

static void disabled_and_manual_sample()
{
    Fixture f;
    f.target.now += 60000;
    f.model.update();
    assert(f.target.pending.empty());
    assert(f.model.enable(true));
    f.model.update();
    assert(f.target.pending.empty()); // Cached measurement is insufficient after arming.
    f.model.receive_sample(20);
    f.model.update();
    assert(f.target.pending.size() == 1);
    f.model.enable(false);
    f.target.deliver();
    assert(f.target.sent.empty());
    Fixture reboot;
    assert(!reboot.model.state().enabled);
}

static void wire_and_signed_encoding()
{
    Fixture f;
    auto p = f.send(21.26f);
    assert(p.sa.to_string() == "50.00.00");
    assert(p.da.to_string() == "20.00.01");
    assert(static_cast<int>(p.command.dataType) == 2);
    assert(p.messages.size() == 1 && p.messages[0].messageNumber == MessageNumber::VAR_in_temp_external_f);
    assert(p.messages[0].type == MessageSetType::Variable && p.messages[0].value == 213);
    auto bytes = p.encode();
    bytes[15] ^= 1;
    Packet invalid;
    assert(invalid.decode(bytes).type == DecodeResultType::Discard);
    Fixture negative;
    negative.model.options.minimum = -20;
    negative.model.options.max_step = 20;
    negative.model.receive_sample(0);
    negative.model.receive_sample(-5);
    negative.send(-5);
    assert(static_cast<int16_t>(negative.target.sent.back().messages[0].value) == -50);
    assert(Address::get_my_address().klass == AddressClass::JIGTester);
}

static void cool_echo_then_report()
{
    Fixture f;
    f.send();
    f.report(260);
    assert(f.model.state().phase == ExternalTemperaturePhase::AwaitEcho);
    f.echo();
    assert(f.model.state().phase == ExternalTemperaturePhase::AwaitReport);
    f.target.now += 29000;
    f.report();
    assert(f.model.state().phase == ExternalTemperaturePhase::Following);
    assert(f.model.state().reported_match && f.model.state().enabled);
    f.model.update();
    assert(f.target.pending.empty());
    f.target.now += 16000;
    f.model.receive_sample(20);
    f.model.update();
    assert(f.target.pending.size() == 1); // One refresh, no duplicate or retry.
}

static void report_then_echo()
{
    Fixture f;
    f.send();
    f.report();
    assert(f.model.state().phase == ExternalTemperaturePhase::AwaitEcho);
    f.echo();
    assert(f.model.state().phase == ExternalTemperaturePhase::Following);
    f.report(220);
    f.reason("reported_temperature_diverged");
}

static void ack_is_not_acceptance()
{
    Fixture f;
    f.send();
    observe(f.model, f.response(DataType::Ack));
    f.report();
    assert(f.model.state().phase == ExternalTemperaturePhase::AwaitEcho);
    f.target.now += 5000;
    f.model.update();
    f.reason("response_timeout");
    assert(f.target.sent.size() == 1 && f.target.pending.empty());
    f.model.receive_sample(20);
    f.model.update();
    assert(!f.model.state().enabled); // No automatic recovery.
}

static void correlation()
{
    for (unsigned mutation = 0; mutation < 8; ++mutation)
    {
        Fixture f;
        f.send();
        auto p = f.response();
        if (mutation == 0) p.sa = Address::parse("20.00.02");
        if (mutation == 1) p.da = Address::parse("80.00.00");
        if (mutation == 2) ++p.command.packetNumber;
        if (mutation == 3) p.command.dataType = DataType::Notification;
        if (mutation == 4) p.messages[0].messageNumber = MessageNumber::VAR_in_temp_target_f;
        if (mutation == 5) p.command.packetType = PacketType::Install;
        if (mutation == 6) p.command.protocolVersion = 1;
        if (mutation == 7) p.command.packetInformation = false;
        observe(f.model, p);
        assert(f.model.state().phase == ExternalTemperaturePhase::AwaitEcho);
        f.echo();
        f.report();
        assert(f.model.state().phase == ExternalTemperaturePhase::Following);
    }
}

static void rejected_and_unsupported()
{
    for (int value : {199, 0xFFFF})
    {
        Fixture f;
        f.send();
        auto p = f.response();
        p.messages[0].value = value;
        observe(f.model, p);
        f.reason("echo_mismatch_or_unsupported");
    }
    Fixture nack;
    nack.send();
    observe(nack.model, nack.response(DataType::Nack));
    nack.reason("nack");
}

static void late_response()
{
    Fixture f;
    f.send();
    f.target.now += 5000;
    f.echo(); // Must reject even before the component loop checks the timeout.
    f.reason("response_timeout");
}

static void heating_does_not_follow()
{
    Fixture f(0, Mode::Heat);
    f.send();
    f.echo();
    f.report(260);
    f.target.now += f.model.options.verification_timeout;
    f.model.receive_sample(20);
    f.status(f.model.state().mode);
    f.model.update();
    f.reason("reported_temperature_not_following");
    assert(f.target.sent.size() == 1); // No speculative sensor-selection/fallback writes.
}

static void late_report()
{
    Fixture f;
    f.send();
    f.echo();
    f.target.now += f.model.options.verification_timeout;
    f.model.receive_sample(20);
    f.status(f.model.state().mode);
    f.report();
    f.reason("reported_temperature_not_following");
}

static void invalid_measurements()
{
    for (float value : {NAN, INFINITY, -INFINITY, 4.9f, 40.1f, 26.0f})
    {
        Fixture f;
        f.send();
        f.model.receive_sample(value);
        assert(!f.model.state().enabled && !f.model.state().fresh);
        assert(f.model.state().failures == 1);
    }
    Fixture sentinel;
    sentinel.model.options.minimum = -20;
    sentinel.model.receive_sample(-0.1f);
    assert(!sentinel.model.state().fresh);
}

static void freshness_and_rollover()
{
    Fixture f;
    f.arm();
    f.target.now += 120001;
    f.target.deliver();
    f.reason("sensor_stale");
    assert(f.target.sent.empty());
    Fixture wrap(UINT32_MAX - 32000);
    wrap.send();
    wrap.target.now += 3000; // millis wraps while waiting for the response.
    wrap.echo();
    wrap.report();
    assert(wrap.model.state().phase == ExternalTemperaturePhase::Following);
    wrap.target.now += 120001;
    wrap.model.update();
    wrap.reason("sensor_stale");
}

static void queue_expiry_and_capacity()
{
    Fixture f;
    f.arm();
    f.target.now += 5000;
    f.target.deliver();
    f.reason("queue_timeout");
    assert(f.target.sent.empty());
    Fixture full;
    full.target.full = true;
    assert(full.model.enable(true));
    full.model.receive_sample(20);
    full.model.update();
    full.reason("queue_full_or_transport_unsupported");
    Fixture stalled;
    stalled.arm();
    stalled.target.now += 5000;
    stalled.model.update();
    stalled.reason("queue_timeout");
    stalled.target.deliver();
    assert(stalled.target.sent.empty());
}

static void queued_sample_and_delayed_delivery()
{
    Fixture f;
    f.arm();
    f.target.now += 4000;
    f.target.deliver();
    f.target.now += 1000;
    f.model.update();
    assert(f.model.state().phase == ExternalTemperaturePhase::AwaitEcho); // Deadline from UART, not enqueue.
    Fixture newer;
    newer.arm();
    newer.model.receive_sample(21);
    newer.target.deliver();
    assert(newer.target.sent.empty());
    newer.model.update();
    newer.target.deliver();
    assert(newer.target.sent.back().messages[0].value == 210);
}

static void bus_and_operation_gates()
{
    Fixture f;
    f.arm();
    f.target.ready = false;
    f.target.deliver();
    f.reason("bus_not_ready");
    for (auto mode : {Mode::Auto, Mode::Dry, Mode::Fan})
    {
        Fixture unsupported(0, mode);
        assert(!unsupported.model.enable(true));
        unsupported.reason("unsupported_mode");
    }
    Fixture unknown;
    unknown.target.now += 300001;
    unknown.model.receive_sample(20);
    assert(!unknown.model.enable(true));
    unknown.reason("operating_state_stale");
}

static void power_and_mode_changes()
{
    for (auto pair : {std::make_pair(MessageNumber::ENUM_in_operation_power, 0),
                      std::make_pair(MessageNumber::ENUM_in_operation_mode, 4),
                      std::make_pair(MessageNumber::ENUM_in_operation_power, 255),
                      std::make_pair(MessageNumber::ENUM_in_operation_mode, 255)})
    {
        Fixture f;
        f.arm();
        observe(f.model, message("20.00.01", pair.first, pair.second));
        assert(!f.model.state().enabled);
        f.target.deliver();
        assert(f.target.sent.empty());
        f.status();
        f.model.update();
        assert(!f.model.state().enabled);
    }
}

static void controller_conflicts()
{
    for (const string source : {"50.00.01", "62.00.64", "50.00.00"})
    {
        Fixture f;
        f.arm();
        observe(f.model, message(source, MessageNumber::VAR_in_temp_external_f, 200, DataType::Write));
        f.reason("controller_conflict");
        f.target.deliver();
        assert(f.target.sent.empty());
        f.model.enable(false);
        assert(!f.model.enable(true)); // Latched until reboot and manual source review.
    }
    Fixture passive;
    observe(passive.model, message("62.00.64", MessageNumber::ENUM_in_operation_power, 1));
    assert(!passive.model.enable(true));
    Fixture own;
    auto packet = own.send();
    assert(own.model.owns_loopback(packet));
    observe(own.model, packet, true);
    assert(own.model.state().enabled);
    packet.command.packetType = PacketType::Install;
    assert(!own.model.owns_loopback(packet));
}

static void observation_and_configuration()
{
    ExternalTarget t;
    ExternalRoomTemperature m(&t, "20.00.01", "50.00.00");
    m.begin();
    t.ready = false;
    m.update();
    t.now = 100000;
    t.ready = true;
    m.update();
    m.receive_sample(20);
    assert(!m.enable(true));
    assert(string(m.state().reason) == "observing");
    for (const auto &source : {"80.00.00", "50.ff.00", "50.00.ff", "bad"})
    {
        ExternalRoomTemperature invalid(&t, "20.00.01", source);
        invalid.begin();
        assert(!invalid.enable(true));
        assert(string(invalid.state().reason) == "invalid_configuration");
    }
    ExternalRoomTemperature non_nasa(&t, "00", "50.00.00");
    non_nasa.begin();
    assert(!non_nasa.enable(true));
}

static void session_cancellation_and_reentrancy()
{
    Fixture f;
    f.arm();
    f.model.enable(false);
    assert(f.model.enable(true));
    f.model.receive_sample(21);
    f.model.update();
    assert(f.target.pending.size() == 2);
    f.target.deliver(); // An old generation must not send after rearm.
    assert(f.target.sent.empty());
    f.target.deliver();
    assert(f.target.sent.size() == 1 && f.target.sent[0].messages[0].value == 210);
    Fixture callback;
    callback.model.on_change = [&callback](const ExternalTemperatureState &state) {
        if (state.phase == ExternalTemperaturePhase::Queued) callback.model.enable(false);
    };
    assert(callback.model.enable(true));
    callback.model.receive_sample(20);
    callback.model.update();
    assert(callback.target.pending.empty() && !callback.model.state().enabled);
}

static void operating_fields_before_evidence()
{
    for (const auto number : {MessageNumber::ENUM_in_operation_power, MessageNumber::ENUM_in_operation_mode})
    {
        Fixture f;
        f.send();
        f.echo();
        unsigned following_events = 0;
        f.model.on_change = [&](const ExternalTemperatureState &state) {
            if (state.phase == ExternalTemperaturePhase::Following) ++following_events;
        };
        auto p = message("20.00.01", MessageNumber::VAR_in_temp_room_f, 200);
        MessageSet operation(number);
        operation.value = 0; // OFF or mode Auto. Even though temperature appears first on the wire.
        p.messages.push_back(operation);
        observe(f.model, p);
        assert(!f.model.state().enabled && !f.model.state().reported_match && following_events == 0);
    }
}

static void stopping_is_not_restoration()
{
    Fixture f;
    f.send();
    f.echo();
    f.report();
    assert(f.model.state().phase == ExternalTemperaturePhase::Following);
    f.model.enable(false);
    assert(!f.model.state().reported_match);
    assert(string(f.model.state().reason) == "manual_disable_fallback_unverified");
    // Last physical state is unknown: retain last TX/report, never fabricate an NTC reading.
    assert(f.model.state().transmitted == 20 && f.model.state().reported == 20);
    for (unsigned i = 0; i < 10; ++i)
    {
        f.target.now += 60000;
        f.model.receive_sample(21);
        f.status();
        f.model.update();
    }
    assert(f.target.sent.size() == 1 && f.target.pending.empty());
    // Reboot only the sender, keeping the transport's record of the previous write.
    ExternalRoomTemperature reboot(&f.target, "20.00.01", "50.00.00");
    reboot.begin();
    reboot.receive_sample(21);
    reboot.update();
    f.target.now += 300000;
    reboot.update();
    assert(!reboot.state().enabled && std::isnan(reboot.state().transmitted));
    assert(f.target.sent.size() == 1 && f.target.pending.empty());
}

static void stale_after_success_has_no_fallback()
{
    Fixture f;
    f.send();
    f.echo();
    f.report();
    // Stand-in for Zigbee report loss / HA silence, not a real sensor/network simulation.
    f.target.now += 120001;
    f.model.update();
    f.reason("sensor_stale");
    f.model.receive_sample(20);
    f.status();
    f.model.update();
    assert(!f.model.state().enabled); // Freshness returning does not automatically rearm.
    assert(f.target.sent.size() == 1 && f.target.pending.empty());
    assert(f.model.state().transmitted == 20);
}

static void cached_republication_is_not_physical_freshness()
{
    Fixture f;
    // No source-acquisition timestamp/sequence reaches receive_sample(float).
    // Equal repeated floats could be real measurements OR cached HA data: document the gap.
    for (unsigned i = 0; i < 10; ++i)
    {
        f.target.now += 60000;
        f.model.receive_sample(20);
        f.model.update();
        assert(f.model.state().fresh);
    }
    assert(!f.model.state().enabled && f.target.sent.empty() && f.target.pending.empty());
    f.target.now += 120001;
    f.model.update();
    assert(!f.model.state().fresh);
}

static void invalidation_before_delivery_has_no_release_packet()
{
    Fixture f;
    f.arm();
    f.model.enable(false);
    f.target.deliver();
    f.model.update();
    assert(f.target.sent.empty() && f.target.pending.empty());
    // Exercise the bus-unavailable guard; an actual ESP crash cannot run this callback.
    Fixture loss;
    loss.arm();
    loss.target.ready = false;
    loss.target.deliver();
    loss.reason("bus_not_ready");
    assert(loss.target.sent.empty() && loss.target.pending.empty());
}

static void opt_in_release_on_stop()
{
    Fixture f(0, Mode::Heat, true);
    f.send(21.3f);
    f.model.enable(false);
    assert(f.target.sent.size() == 1 && string(f.model.state().release_status) == "pending");
    assert(!f.model.enable(true)); // An enable cannot race a queued release.
    f.model.update();
    assert(f.target.pending.size() == 1);
    f.target.deliver();
    assert(f.target.sent.size() == 2);
    auto p = f.target.sent.back();
    assert(p.sa.to_string() == "50.00.00" && p.da.to_string() == "20.00.01");
    assert(p.command.dataType == DataType::Write);
    assert(p.messages.size() == 1 && p.messages[0].messageNumber == MessageNumber::VAR_in_temp_external_f);
    assert(static_cast<uint16_t>(p.messages[0].value) == 0x7FFF);
    assert(f.model.owns_loopback(p));
    observe(f.model, p, true);
    observe(f.model, f.response(DataType::Ack));
    f.report(220);
    assert(!f.model.state().enabled && !f.model.state().reported_match);
    assert(string(f.model.state().release_status) == "sent_unverified");
    assert(f.model.state().transmitted == 21.3f); // Never report the marker as a temperature.
    f.model.enable(false);
    f.model.update();
    assert(f.target.pending.empty() && f.target.sent.size() == 2);
}

static void delayed_report_and_separate_operating_freshness()
{
    Fixture f(0, Mode::Heat);
    f.send();
    f.echo();
    f.target.now += 162000;
    f.model.receive_sample(20);
    f.status(Mode::Heat);
    f.report();
    assert(f.model.state().phase == ExternalTemperaturePhase::Following);
    Fixture long_age;
    long_age.model.options.max_age = 7200000;
    long_age.target.now += 300001;
    assert(!long_age.model.enable(true));
    long_age.reason("operating_state_stale");
}

static void experimental_sender_rejects_custom_local_identity()
{
    auto previous = Address::get_my_address();
    Address::set_my_address(Address::parse("62.00.ff"));
    ExternalTarget target;
    ExternalRoomTemperature model(&target, "20.00.01", "50.00.00");
    model.begin();
    assert(!model.enable(true));
    assert(string(model.state().reason) == "invalid_configuration");
    assert(target.pending.empty() && target.sent.empty());
    Address::set_my_address(previous);
}

static void release_response_correlation()
{
    for (int variant = 0; variant < 3; ++variant)
    {
        Fixture f(0, Mode::Heat, true);
        f.send(21.3f);
        f.model.enable(false);
        f.model.update();
        f.target.deliver();
        assert(!f.model.enable(true));
        auto response = f.response();
        response.messages[0].value = 213; // the unit echoes its previous value, not 0x7FFF
        auto wrong = response;
        wrong.command.packetNumber++;
        observe(f.model, wrong);
        wrong = response;
        wrong.sa = Address::parse("20.00.02");
        observe(f.model, wrong);
        wrong = response;
        wrong.da = Address::parse("50.00.01");
        observe(f.model, wrong);
        wrong = response;
        wrong.messages[0].messageNumber = MessageNumber::VAR_in_temp_room_f;
        observe(f.model, wrong);
        observe(f.model, f.response(DataType::Ack));
        assert(string(f.model.state().release_status) == "sent_unverified");
        if (variant == 0)
            observe(f.model, response);
        else if (variant == 1)
            observe(f.model, f.response(DataType::Nack));
        else
        {
            f.target.now += f.model.options.response_timeout;
            f.model.update();
            observe(f.model, response);
        }
        assert(string(f.model.state().release_status) == (variant == 0 ? "response_received_unverified" : variant == 1 ? "nack_unverified" : "no_response_unverified"));
        assert(!f.model.state().enabled && !f.model.state().reported_match);
        assert(f.target.sent.size() == 2 && f.target.pending.empty());
    }
}

static void release_on_stale_and_invalid()
{
    for (bool stale : {true, false})
    {
        Fixture f(0, Mode::Heat, true);
        f.send();
        f.echo();
        f.report();
        if (stale)
            f.target.now += f.model.options.max_age + 1;
        else
            f.model.receive_sample(NAN);
        f.model.update();
        f.model.update(); // A fault in update is serviced on the next loop.
        assert(!f.model.state().enabled && f.target.pending.size() == 1);
        f.target.deliver();
        assert(f.target.sent.size() == 2 && string(f.model.state().release_status) == "sent_unverified");
        assert(static_cast<uint16_t>(f.target.sent.back().messages[0].value) == 0x7FFF);
        f.model.receive_sample(20);
        f.model.update();
        assert(f.target.pending.empty() && !f.model.state().enabled);
    }
}

static void release_guards_and_reboot()
{
    {
        Fixture f(0, Mode::Heat, true);
        f.arm();
        f.model.enable(false);
        f.target.deliver();
        f.model.update();
        assert(f.target.sent.empty() && f.target.pending.empty());
    }
    for (int stop : {0, 1, 2, 3})
    {
        Fixture f(0, Mode::Heat, true);
        f.send();
        f.model.enable(false);
        if (stop == 0) f.target.full = true;
        f.model.update();
        if (stop != 0)
        {
            if (stop == 1) f.target.ready = false;
            if (stop == 2) f.target.now += 5000;
            if (stop == 3) observe(f.model, message("62.00.64", MessageNumber::ENUM_in_operation_power, 1));
            f.target.deliver();
        }
        assert(f.target.sent.size() == 1 && f.target.pending.empty());
        assert(string(f.model.state().release_status) ==
               (stop == 0 ? "queue_rejected_unverified" : stop == 2 ? "timeout_unverified" : "blocked_unverified"));
        f.target.ready = true;
        f.target.full = false;
        f.model.update();
        assert(f.target.pending.empty()); // Never retry automatically.
    }
    Fixture prior(0, Mode::Heat, true);
    prior.send();
    ExternalRoomTemperature reboot(&prior.target, "20.00.01", "50.00.00");
    reboot.options.release_on_stop = true;
    reboot.begin();
    reboot.enable(false);
    reboot.update();
    assert(prior.target.sent.size() == 1 && prior.target.pending.empty());
}

static Packet raw_packet(const char *hex)
{
    Packet packet;
    auto bytes = hex_to_bytes(hex);
    assert(packet.decode(bytes).type == DecodeResultType::Processed);
    return packet;
}

static Packet begin_release(Fixture &f)
{
    f.send();
    f.model.enable(false);
    f.model.update();
    f.target.deliver();
    assert(f.target.sent.size() == 2);
    return f.target.sent.back();
}

static void release_retry_is_bounded()
{
    for (uint32_t start : {0u, UINT32_MAX - 33000u})
    {
        Fixture f(start, Mode::Heat, true, true);
        auto first = begin_release(f);
        f.target.now += f.model.options.response_timeout - 1;
        f.model.update();
        assert(f.target.pending.empty());
        ++f.target.now;
        f.model.update();
        assert(f.target.pending.size() == 1);
        assert(!f.model.enable(true));
        f.model.enable(false); // Repeated disable must not reset the retry budget.
        f.model.update();
        assert(f.target.pending.size() == 1);
        f.target.deliver();
        assert(f.target.sent.size() == 3);
        auto retry = f.target.sent.back();
        assert(retry.sa.to_string() == "50.00.00" && retry.da.to_string() == "20.00.01");
        assert(retry.command.dataType == DataType::Write && retry.command.packetNumber != first.command.packetNumber);
        assert(retry.messages.size() == 1 && retry.messages[0].messageNumber == MessageNumber::VAR_in_temp_external_f);
        assert(retry.messages[0].value == 0x7FFF && f.model.owns_loopback(retry));
        f.target.now += f.model.options.response_timeout;
        f.model.update();
        f.target.now += 60000;
        f.model.update();
        assert(f.target.pending.empty() && f.target.sent.size() == 3);
        assert(string(f.model.state().release_status) == "no_response_unverified");
        assert(!f.model.state().enabled && !f.model.state().reported_match);
    }
}

static void release_retry_only_without_ack_or_response()
{
    for (auto type : {DataType::Ack, DataType::Nack, DataType::Response})
    {
        Fixture f(0, Mode::Heat, true, true);
        begin_release(f);
        auto reply = f.response(type);
        if (type == DataType::Response) reply.messages[0].value = 225;
        observe(f.model, reply);
        f.target.now += f.model.options.response_timeout;
        f.model.update();
        assert(f.target.pending.empty() && f.target.sent.size() == 2);
        assert(string(f.model.state().release_status) == (type == DataType::Ack ? "no_response_unverified" :
               type == DataType::Nack ? "nack_unverified" : "response_received_unverified"));
    }
    Fixture off(0, Mode::Heat, true);
    begin_release(off);
    off.target.now += off.model.options.response_timeout;
    off.model.update();
    assert(off.target.pending.empty() && off.target.sent.size() == 2);
}

static void release_retry_late_reply_cancels_queued_write()
{
    for (auto type : {DataType::Response, DataType::Nack, DataType::Ack})
    {
        Fixture f(0, Mode::Heat, true, true);
        f.model.options.response_timeout = 1000;
        auto first = begin_release(f);
        auto reply = f.response(type);
        if (type == DataType::Response) reply.messages[0].value = 225;
        f.target.now += 1000;
        f.model.update();
        assert(f.target.pending.size() == 1 && f.model.owns_loopback(first));
        // A wrong packet number or unrelated response cannot cancel the retry.
        auto wrong = reply;
        ++wrong.command.packetNumber;
        observe(f.model, wrong);
        assert(!f.model.enable(true));
        observe(f.model, reply);
        f.target.deliver();
        assert(f.target.sent.size() == 2);
        assert(string(f.model.state().release_status) == (type == DataType::Ack ? "no_response_unverified" :
               type == DataType::Nack ? "nack_unverified" : "response_received_unverified"));
    }
}

static void release_retry_ignores_first_reply_after_second_send()
{
    Fixture f(0, Mode::Heat, true, true);
    f.model.options.response_timeout = 1000;
    auto first = begin_release(f);
    auto old_reply = f.response();
    old_reply.messages[0].value = 225;
    f.target.now += 1000;
    f.model.update(); f.target.deliver();
    assert(f.model.owns_loopback(first));
    observe(f.model, old_reply);
    assert(string(f.model.state().release_status) == "sent_unverified");
    assert(!f.model.enable(true));
    auto current_reply = f.response();
    current_reply.messages[0].value = 225;
    observe(f.model, current_reply);
    assert(string(f.model.state().release_status) == "response_received_unverified");
    assert(f.target.sent.size() == 3 && f.target.pending.empty());
}

static void release_retry_guard_failures_are_terminal()
{
    for (int scenario = 0; scenario < 5; ++scenario)
    {
        Fixture f(0, Mode::Heat, true, true);
        begin_release(f);
        if (scenario == 0) { f.target.ready = false; f.model.update(); f.target.ready = true; }
        if (scenario == 1) f.target.full = true;
        f.target.now += f.model.options.response_timeout + (scenario == 2 ? 5000 : 0);
        f.model.update();
        if (scenario == 3 || scenario == 4)
        {
            assert(f.target.pending.size() == 1);
            if (scenario == 3) observe(f.model, message("62.00.64", MessageNumber::ENUM_in_operation_power, 1));
            else f.target.ready = false;
            f.target.deliver();
        }
        f.target.ready = true; f.target.full = false;
        f.target.now += 30000;
        f.model.update();
        assert(f.target.pending.empty() && f.target.sent.size() == 2);
        assert(!f.model.state().enabled);
    }
    Fixture prior(0, Mode::Heat, true, true);
    begin_release(prior);
    ExternalRoomTemperature reboot(&prior.target, "20.00.01", "50.00.00");
    reboot.options.release_on_stop = reboot.options.release_retry = true;
    reboot.begin(); reboot.enable(false);
    prior.target.now += 10000;
    reboot.update();
    assert(prior.target.pending.empty() && prior.target.sent.size() == 2);
}

static void release_raw_replay_and_debug_correlation()
{
    // Actual CRC-checked frames from Lukas, PR #406 comment 8234399993.
    struct Capture { const char *tx, *rx, *report, *log_value, *stop; int pn, value; };
    const Capture captures[] = {
        {"320012500000200000c012250142037fff1b9034", "320012200000500000c0152501420300e1225934",
         "32001e200000b000ffc0148304420200d24203010a4205019f420601b89d3734", "encoded=225", nullptr, 0x25, 225},
        {"320012500000200000c012280142037fff55d334", "320012200000500000c0152801420300e07c3b34",
         "32001e200000b000ffc0145b04420200d24203010a4205017742060156a7e634", "encoded=224", "320014200000b300ffc014560240000040060011ae34", 0x28, 224},
        {"320012500000200000c0122e0142037fffd83234", "320012200000500000c0152e01420300de264734",
         "32001e200000b000ffc0141804420200f0420301074205016e42060157199134", "encoded=222", "320037200000b300ffc014150c400001400103400203400601400701402800403500405901413600420100f042110015440e00010311d39e34", 0x2e, 222},
    };
    for (const auto &c : captures)
    {
        Fixture f(0, Mode::Heat, true, true, "20.00.00");
        f.model.options.debug = true;
        f.send(c.value / 10.0f);
        // Choose the next real Packet::create sequence number to match the capture.
        unsigned attempts = 0;
        while (Packet::create(Address::parse("20.00.00"), DataType::Read, MessageNumber::VAR_in_temp_external_f, 0).command.packetNumber != c.pn - 1)
            assert(++attempts < 256);
        if (c.stop)
        {
            auto stop = raw_packet(c.stop);
            f.model.observe(stop);
            f.reason(c.pn == 0x28 ? "unit_off" : "mode_changed");
        }
        else f.model.enable(false);
        f.model.update(); f.target.deliver();
        assert(f.target.sent.back().encode() == hex_to_bytes(c.tx));
        vector<string> lines;
        auto previous = std::move(esphome::test_log_sink);
        esphome::test_log_sink = [&](const char *, const char *, const string &line) { lines.push_back(line); };
        auto response = raw_packet(c.rx);
        f.model.observe(response);
        assert(string(f.model.state().release_status) == "response_received_unverified");
        auto report = raw_packet(c.report);
        f.target.now += 3000;
        f.model.observe(report);
        esphome::test_log_sink = std::move(previous);
        bool rx = false, value = false, notification = false;
        for (const auto &line : lines)
        {
            if (line.find("event=rx ") != string::npos && line.find("type=5") != string::npos)
                rx = line.find("correlated=0 release_correlated=1") != string::npos;
            if (line.find("event=rx_value msg=4203") != string::npos && line.find(c.log_value) != string::npos)
                value = line.find("correlated=0 release_correlated=1") != string::npos;
            if (line.find("event=rx ") != string::npos && line.find("type=4") != string::npos)
                notification = line.find("release_correlated=0") != string::npos;
        }
        assert(rx && value && notification);
        assert(!f.model.state().enabled && !f.model.state().reported_match);
    }
}

// Align the encoder's rolling sequence to an actual capture without modifying the wire bytes.
static void align_capture_sequence(const Packet &capture)
{
    unsigned attempts = 0;
    while (Packet::create(capture.da, DataType::Read, MessageNumber::VAR_in_temp_external_f, 0).command.packetNumber !=
           static_cast<uint8_t>(capture.command.packetNumber - 1))
        assert(++attempts < 256);
}

static void lukas_supervised_log_transactions()
{
    // Isolated replay of real frames, not a reconstruction of the entire installation.
    // Establish a fresh heating/session precondition in each fixture, then preserve captured
    // offsets between TX, the correlated Response and independent Notifications.
    ifstream input("test/fixtures/external_temperature/lukas/supervised_6753db2.tsv");
    assert(input.good());
    string kind, tx_hex, echo_hex, first_report_hex, extra, extra_hex;
    int echo_ms, first_report_ms, value, final_value;
    unsigned writes = 0, readbacks = 0, strict_matches = 0, releases = 0;
    while (input >> kind >> tx_hex >> echo_ms >> echo_hex >> first_report_ms >> first_report_hex
                 >> extra >> extra_hex >> value >> final_value)
    {
        auto tx = raw_packet(tx_hex.c_str());
        auto echo = raw_packet(echo_hex.c_str());
        assert(tx.sa.to_string() == "50.00.00" && tx.da.to_string() == "20.00.02");
        assert(tx.command.dataType == DataType::Write && tx.messages.size() == 1);
        assert(tx.messages[0].messageNumber == MessageNumber::VAR_in_temp_external_f);
        assert(echo.sa.to_string() == "20.00.02" && echo.da.to_string() == "50.00.00");
        assert(echo.command.dataType == DataType::Response);
        assert(echo.command.packetNumber == tx.command.packetNumber && echo.messages.size() == 1);
        assert(echo.messages[0].messageNumber == MessageNumber::VAR_in_temp_external_f && echo.messages[0].value == value);
        assert(echo_ms >= 0 && echo_ms < 1000);
        if (kind == "W")
        {
            ++writes;
            Fixture f(0, Mode::Heat, false, false, "20.00.02");
            // The capture uses up to ~164 s until the strict report; keep the isolated
            // temperature sample valid, and refresh synthetic operating state as needed.
            f.model.options.max_age = 300000;
            align_capture_sequence(tx);
            assert(f.send(value / 10.0f).encode() == hex_to_bytes(tx_hex));
            const uint32_t sent_at = f.target.now;
            f.target.now = sent_at + echo_ms;
            f.model.observe(echo);
            assert(f.model.state().phase == ExternalTemperaturePhase::AwaitReport);
            assert(!f.model.state().reported_match && !f.model.state().external_reported_match);
            const int strict_ms = stoi(extra);
            vector<pair<int, string>> notifications;
            if (first_report_ms >= 0) notifications.emplace_back(first_report_ms, first_report_hex);
            if (strict_ms >= 0) notifications.emplace_back(strict_ms, extra_hex);
            sort(notifications.begin(), notifications.end());
            notifications.erase(unique(notifications.begin(), notifications.end()), notifications.end());
            for (const auto &entry : notifications)
            {
                assert(entry.first >= echo_ms && entry.first < 300000);
                f.target.now = sent_at + entry.first;
                f.status(Mode::Heat);
                auto notification = raw_packet(entry.second.c_str());
                assert(notification.command.dataType == DataType::Notification);
                assert(notification.sa.to_string() == "20.00.02");
                f.model.observe(notification);
                if (entry.first == first_report_ms && entry.second == first_report_hex)
                {
                    assert(f.model.state().external_reported_match);
                    ++readbacks;
                }
            }
            if (strict_ms >= 0)
            {
                assert(f.model.state().phase == ExternalTemperaturePhase::Following);
                assert(f.model.state().reported_match);
                assert(f.model.status_text().find("last_verification=reported_match") != string::npos);
                ++strict_matches;
            }
            else
            {
                // The real run was stopped before a strict 4204 match; missing evidence
                // must never be turned into confirmed control by the correlated Response.
                assert(f.model.state().phase == ExternalTemperaturePhase::AwaitReport);
                assert(f.model.status_text().find("last_verification=none") != string::npos);
            }
            assert(f.target.sent.size() == 1 && f.target.pending.empty());
        }
        else
        {
            assert(kind == "R" && tx.messages[0].value == 0x7FFF);
            // The first three releases were without retry; the next three had it enabled.
            Fixture f(0, Mode::Heat, true, releases >= 3, "20.00.02");
            ++releases;
            f.send(value / 10.0f);
            align_capture_sequence(tx);
            if (extra == "manual") f.model.enable(false);
            else
            {
                auto stop = raw_packet(extra_hex.c_str());
                f.model.observe(stop);
                f.reason(extra == "off" ? "unit_off" : "mode_changed");
            }
            f.model.update();
            f.target.deliver();
            assert(f.target.sent.size() == 2 && f.target.sent.back().encode() == hex_to_bytes(tx_hex));
            const uint32_t sent_at = f.target.now;
            f.target.now = sent_at + echo_ms;
            f.model.observe(echo);
            assert(string(f.model.state().release_status) == "response_received_unverified");
            assert(first_report_ms >= echo_ms && first_report_ms < 6000);
            f.target.now = sent_at + first_report_ms;
            auto notification = raw_packet(first_report_hex.c_str());
            assert(notification.sa.to_string() == "20.00.02" && notification.command.dataType == DataType::Notification);
            assert(any_of(notification.messages.begin(), notification.messages.end(), [&](const MessageSet &m) {
                return m.messageNumber == MessageNumber::VAR_in_temp_external_f && m.value == final_value;
            }));
            f.model.observe(notification);
            assert(!f.model.state().enabled && !f.model.state().reported_match);
            assert(string(f.model.state().release_status) == "response_received_unverified");
            assert(f.model.status_text().find("last_verification=none") != string::npos);
            // Even with retry enabled, a matching Response suppresses a second release.
            f.target.now += f.model.options.response_timeout;
            f.model.update();
            assert(f.target.sent.size() == 2 && f.target.pending.empty());
        }
    }
    assert(input.eof());
    assert(writes == 56 && readbacks == 54 && strict_matches == 51 && releases == 6);
}

static void andreas_release_log_transactions()
{
    // Andreas's separate YAML sender sent three releases regardless of Responses.
    // Replay only the two published excerpts, without inventing the third write.
    ifstream input("test/fixtures/external_temperature/andreas/release_20270101.tsv");
    assert(input.good());
    string address, first_tx_hex, first_rx_hex, report_hex, second_tx_hex, second_rx_hex;
    int first_rx_ms, report_ms, second_tx_ms, second_rx_ms, held, restored;
    unsigned excerpts = 0, frames = 0;
    while (input >> address >> first_tx_hex >> first_rx_ms >> first_rx_hex >> report_ms >> report_hex
                 >> second_tx_ms >> second_tx_hex >> second_rx_ms >> second_rx_hex >> held >> restored)
    {
        ++excerpts;
        assert(address == "20.00.00" || address == "20.00.01");
        auto first_tx = raw_packet(first_tx_hex.c_str());
        auto first_rx = raw_packet(first_rx_hex.c_str());
        auto second_tx = raw_packet(second_tx_hex.c_str());
        auto second_rx = raw_packet(second_rx_hex.c_str());
        frames += 4;
        auto check_exchange = [&](Packet &tx, Packet &rx, int value) {
            assert(tx.sa.to_string() == "50.00.00" && tx.da.to_string() == address);
            assert(tx.command.dataType == DataType::Write && tx.messages.size() == 1);
            assert(tx.messages[0].messageNumber == MessageNumber::VAR_in_temp_external_f);
            assert(tx.messages[0].value == 0x7FFF);
            assert(rx.sa.to_string() == address && rx.da.to_string() == "50.00.00");
            assert(rx.command.dataType == DataType::Response && rx.messages.size() == 1);
            assert(rx.command.packetNumber == tx.command.packetNumber);
            assert(rx.messages[0].messageNumber == MessageNumber::VAR_in_temp_external_f);
            assert(rx.messages[0].value == value);
        };
        check_exchange(first_tx, first_rx, held);
        check_exchange(second_tx, second_rx, restored);
        assert(first_tx.command.packetNumber != second_tx.command.packetNumber);
        assert(held != restored);
        assert(first_rx_ms > 0 && first_rx_ms < 1000);
        assert(first_rx_ms < second_tx_ms && second_tx_ms < second_rx_ms);
        Packet report;
        if (report_ms >= 0)
        {
            ++frames;
            assert(first_rx_ms < report_ms && report_ms < second_tx_ms);
            report = raw_packet(report_hex.c_str());
            assert(report.sa.to_string() == address && report.command.dataType == DataType::Notification);
            assert(any_of(report.messages.begin(), report.messages.end(), [&](const MessageSet &m) {
                return m.messageNumber == MessageNumber::VAR_in_temp_external_f && m.value == restored;
            }));
        }
        else
            assert(report_hex == "-");

        for (bool retry : {false, true})
        {
            // Synthetic precondition only: the excerpts begin at release, not at the
            // original normal write. The first old-value Response is captured evidence.
            Fixture f(0, Mode::Heat, true, retry, address);
            // Fresh pre-arm samples establish the synthetic held temperature without
            // altering the production step guard (the capture starts at release).
            f.model.receive_sample(24.0f);
            f.model.receive_sample(held / 10.0f);
            f.send(held / 10.0f);
            align_capture_sequence(first_tx);
            f.model.enable(false);
            f.model.update();
            f.target.deliver();
            assert(f.target.sent.size() == 2 && f.target.sent.back().encode() == hex_to_bytes(first_tx_hex));
            const uint32_t sent_at = f.target.now;
            f.target.now = sent_at + first_rx_ms;
            f.model.observe(first_rx);
            assert(string(f.model.state().release_status) == "response_received_unverified");
            if (report_ms >= 0)
            {
                f.target.now = sent_at + report_ms;
                f.model.observe(report);
                assert(std::fabs(f.model.state().external_reported - restored / 10.0f) < 0.01f);
            }
            else
                assert(std::isnan(f.model.state().external_reported)); // No Notification in this excerpt.

            // The second TX belongs to the separate YAML experiment. The PR must
            // not emit it after a correlated first Response; its unmatched reply
            // must not restart the session or upgrade the release to verified.
            f.target.now = sent_at + second_tx_ms;
            f.model.update();
            assert(f.target.pending.empty() && f.target.sent.size() == 2);
            f.target.now = sent_at + second_rx_ms;
            f.model.observe(second_rx);
            f.target.now = sent_at + 2 * f.model.options.response_timeout + 1000;
            f.model.update();
            assert(f.target.pending.empty() && f.target.sent.size() == 2);
            assert(string(f.model.state().release_status) == "response_received_unverified");
            assert(!f.model.state().enabled && !f.model.state().reported_match && !f.model.state().external_reported_match);
            assert(f.model.status_text().find("last_verification=none") != string::npos);
        }
    }
    assert(input.eof());
    assert(excerpts == 2 && frames == 9);
}

static void release_retry_ignores_outdoor_burst()
{
    // Missing Response traces were from a separate YAML sender, not release writes.
    // Replay the unrelated outdoor notifications during a simulated release timeout.
    Fixture f(0, Mode::Heat, true, true);
    begin_release(f);
    for (const auto *raw : {
        "320037100000b000ffc0148a0c823f00c8800102800302808d00803f008243000082350000805e018031008248ffff801a0182d40000777734",
        "320037100000b000ffc014720c823f00c8800100800302808d00803f008243000082350000805e008031008248ffff801a0082d40000a30534"})
    {
        auto packet = raw_packet(raw);
        f.model.observe(packet);
    }
    f.target.now += f.model.options.response_timeout;
    f.model.update();
    assert(f.target.pending.size() == 1);
    f.target.deliver();
    auto reply = f.response();
    reply.messages[0].value = 224;
    observe(f.model, reply);
    f.target.now += f.model.options.response_timeout;
    f.model.update();
    assert(f.target.sent.size() == 3 && f.target.pending.empty());
    assert(string(f.model.state().release_status) == "response_received_unverified");
    assert(!f.model.state().enabled && !f.model.state().reported_match);
}

// CSV snapshots are HA state-change records, not wire captures. Only the
// temperature/demand values are replayed; response/notification frames and
// their order are synthetic. No physical control claim can be inferred.
struct AndreasSnapshot
{
    string address;
    int sent, external, room, thermo;
};

static AndreasSnapshot andreas_snapshot(const char *file, const char *timestamp)
{
    ifstream input(string("test/fixtures/external_temperature/andreas/") + file);
    assert(input.is_open());
    string line;
    while (getline(input, line))
    {
        if (line.find(string(timestamp) + ",") != 0) continue;
        stringstream row(line);
        vector<string> fields;
        string field;
        while (getline(row, field, ',')) fields.push_back(field);
        assert(fields.size() == 9 && fields[2] == "heat" && fields[3] == "on");
        return {fields[1], static_cast<int>(lround(stod(fields[5]) * 10)),
                static_cast<int>(lround(stod(fields[6]) * 10)),
                static_cast<int>(lround(stod(fields[7]) * 10)), fields[8].find("on") == 0 ? 1 : 0};
    }
    assert(false && "CSV timestamp not found");
    return {};
}

static void andreas_csv_snapshots()
{
    struct Example { const char *file, *timestamp; int sent, reported, room, thermo; };
    const Example captures[] = {
        {"off_period_20.00.00.csv", "2026-12-01T03:14:17.441Z", 240, 240, 210, 1},
        {"off_period_20.00.01.csv", "2026-12-01T03:10:27.030Z", 251, 251, 222, 1},
        {"recent_20.00.00.csv", "2026-12-27T03:00:03.953Z", 240, 240, 212, 1},
        {"recent_20.00.01.csv", "2026-12-29T03:27:02.006Z", 260, 260, 180, 1},
        {"recent_20.00.01.csv", "2026-12-29T03:29:23.818Z", 264, 263, 200, 0},
        {"recent_20.00.01.csv", "2026-12-29T03:32:05.944Z", 266, 266, 236, 0},
    };
    for (const auto &c : captures)
    {
        auto s = andreas_snapshot(c.file, c.timestamp);
        assert(s.sent == c.sent && s.external == c.reported && s.room == c.room && s.thermo == c.thermo);
        for (bool alt : {true, false})
        {
            Fixture f(0, Mode::Heat, false, false, s.address, alt);
            f.model.options.verification_timeout = 45000;
            f.model.receive_sample(23.0f);
            auto write = f.send(s.sent / 10.0f);
            assert(write.messages[0].value == s.sent);
            f.echo();
            f.report(s.room);
            observe(f.model, message(s.address, MessageNumber::ENUM_in_state_thermo, s.thermo));
            assert(f.model.state().phase == ExternalTemperaturePhase::AwaitReport);
            f.external_report(s.external);
            assert(!f.model.state().reported_match);
            if (alt)
            {
                assert(f.model.state().phase == ExternalTemperaturePhase::FollowingExternal);
                assert(f.model.state().external_reported_match && f.model.state().enabled);
                assert(f.model.state().thermo_demand == s.thermo);
                assert(f.model.state().reported == s.room / 10.0f);
                f.target.now += 45000;
                f.model.receive_sample(s.sent / 10.0f);
                f.model.update();
                assert(f.target.pending.size() == 1);
            }
            else
            {
                f.target.now += 45000;
                f.model.update();
                f.reason("reported_temperature_not_following");
                assert(f.target.pending.empty());
            }
        }
    }
}

static void alternative_requires_fresh_notification_and_echo()
{
    // A matching pre-echo Notification, wrong source, unsolicited Response, or
    // pure Response cannot authorize the next write.
    Fixture f(0, Mode::Heat, false, false, "20.00.01", true);
    f.model.options.verification_timeout = 45000;
    f.external_report(200);
    f.send();
    f.external_report(200);
    f.report(170);
    auto wrong = f.response();
    ++wrong.command.packetNumber;
    observe(f.model, wrong);
    observe(f.model, f.response(DataType::Ack));
    assert(f.model.state().phase == ExternalTemperaturePhase::AwaitEcho);
    f.echo();
    assert(f.model.state().phase == ExternalTemperaturePhase::AwaitReport);
    observe(f.model, message("20.00.02", MessageNumber::VAR_in_temp_external_f, 200));
    observe(f.model, f.response()); // duplicate Response isn't a Notification
    assert(!f.model.state().external_reported_match);
    f.external_report(200);
    assert(f.model.state().phase == ExternalTemperaturePhase::FollowingExternal);
    assert(!f.model.state().reported_match && f.model.state().external_reported_match);
    // A second write must clear the previous transaction evidence.
    f.target.now += 45000;
    f.model.receive_sample(20);
    f.model.update(); f.target.deliver(); f.echo();
    f.report(170);
    assert(f.model.state().phase == ExternalTemperaturePhase::AwaitReport && !f.model.state().external_reported_match);
    f.target.now += 45000;
    f.model.update();
    f.reason("external_report_not_following");
}

static void alternative_requires_valid_4204_and_no_late_evidence()
{
    for (int scenario : {0, 1, 2})
    {
        Fixture f(0, Mode::Heat, false, false, "20.00.01", true);
        f.model.options.verification_timeout = 45000;
        f.send(); f.echo();
        if (scenario == 0)
        {
            f.external_report(200); // no post-send 4204
            assert(f.model.state().phase == ExternalTemperaturePhase::AwaitReport);
            f.target.now += 45000; f.model.update();
            f.reason("external_report_not_following");
        }
        else if (scenario == 1)
        {
            f.report(170);
            f.target.now += 45000;
            f.external_report(200); // deadline expired even before loop
            f.reason("external_report_not_following");
        }
        else
        {
            f.external_report(200);
            f.report(0x7fff);
            f.reason("invalid_reported_temperature");
        }
    }
}

static void alternative_divergence_stops_and_releases()
{
    for (int invalid : {199 /* in tolerance */, 190, 0x7fff, 0xffff})
    {
        Fixture f(0, Mode::Heat, true, true, "20.00.01", true);
        f.send(); f.echo();
        f.report(170); f.external_report(200);
        assert(f.model.state().phase == ExternalTemperaturePhase::FollowingExternal);
        f.report(160); // control temperature may change; never a fake 4204 match
        observe(f.model, message(f.model.address(), MessageNumber::ENUM_in_state_thermo, 1));
        assert(f.model.state().enabled && !f.model.state().reported_match);
        f.external_report(invalid);
        if (invalid == 199)
        {
            assert(f.model.state().enabled);
            // Queue a refresh and disqualify it before UART delivery.
            f.target.now += 45000; f.model.receive_sample(20); f.model.update();
            assert(f.target.pending.size() == 1);
            f.external_report(190);
            f.reason("external_report_diverged");
            f.target.deliver(); // canceled refresh, never transmitted
            assert(f.target.sent.size() == 1);
        }
        else f.reason(invalid == 190 ? "external_report_diverged" : "invalid_external_report");
        f.model.update();
        assert(f.target.pending.size() == 1);
        f.target.deliver();
        assert(f.target.sent.size() == 2 && f.target.sent.back().messages[0].value == 0x7fff);
        auto reply = f.response(); reply.messages[0].value = 200;
        observe(f.model, reply);
        assert(string(f.model.state().release_status) == "response_received_unverified");
        assert(!f.model.state().enabled && !f.model.state().external_reported_match);
        f.target.now += 5000; f.model.update();
        assert(f.target.pending.empty()); // no retry after valid response
    }
}

static void alternative_acknowledgement_and_operating_guards()
{
    // Configuration must fail closed even outside Python codegen.
    ExternalTarget target;
    ExternalRoomTemperature unacknowledged(&target, "20.00.01", "50.00.00");
    unacknowledged.options.verify_reported_4203 = true;
    unacknowledged.begin();
    assert(string(unacknowledged.state().reason) == "invalid_configuration");
    for (int stop : {0, 1, 2, 3})
    {
        Fixture f(0, Mode::Heat, false, false, "20.00.01", true);
        f.send(); f.echo(); f.report(170); f.external_report(200);
        assert(f.model.state().phase == ExternalTemperaturePhase::FollowingExternal);
        if (stop == 0) observe(f.model, message(f.model.address(), MessageNumber::ENUM_in_operation_power, 0));
        if (stop == 1) f.status(Mode::Fan);
        if (stop == 2) { f.target.ready = false; f.model.update(); }
        if (stop == 3) { f.target.now += f.model.options.max_age + 1; f.model.update(); }
        f.reason(stop == 0 ? "unit_off" : stop == 1 ? "mode_changed" : stop == 2 ? "bus_not_ready" : "sensor_stale");
        assert(f.target.sent.size() == 1 && f.target.pending.empty());
    }
}

static void multi_device_and_decoder()
{
    Fixture f;
    ExternalRoomTemperature second(&f.target, "20.00.02", "50.00.00");
    second.begin();
    auto p = f.send();
    NasaProtocol protocol;
    protocol.register_external_temperature(&f.model);
    protocol.register_external_temperature(&second);
    protocol.process_external_packet(p); // Own echo is recognized across configured devices.
    assert(f.model.state().enabled && second.state().failures == 0);
    observe(f.model, message("20.00.02", MessageNumber::VAR_in_temp_room_f, 200));
    assert(std::isnan(f.model.state().reported));
    // End-to-end process_data observer hook is only reached for valid NASA frames.
    auto *shared = static_cast<NasaProtocol *>(get_protocol("20.00.01"));
    shared->register_external_temperature(&f.model);
    auto bytes = message("62.00.64", MessageNumber::ENUM_in_operation_power, 1).encode();
    protocol_processing = ProtocolProcessing::NASA;
    bytes[15] ^= 1;
    assert(process_data(bytes, &f.target).type == DecodeResultType::Discard);
    assert(f.model.state().enabled);
    bytes[15] ^= 1;
    assert(process_data(bytes, &f.target).type == DecodeResultType::Processed);
    f.reason("controller_conflict");
    // This is the final case: the shared protocol holds the fixture pointer until process exit.
}

static void status_retains_last_verification_independently_of_current_transaction()
{
    for (bool alternative : {false, true})
    {
        Fixture f(0, Mode::Heat, false, false, "20.00.01", alternative);
        auto status = [&]() { return f.model.status_text(); };
        assert(status().find("last_verification=none") != string::npos);
        f.send(); f.echo(); f.report(alternative ? 170 : 200);
        if (alternative) f.external_report(200);
        const string match = alternative ? "last_verification=external_reported_match" : "last_verification=reported_match";
        assert(status().find(match) != string::npos);
        f.target.now += 45000;
        f.model.receive_sample(21);
        f.model.update();
        assert(status().find("queued:write_scheduled") == 0 && status().find(match) != string::npos);
        f.target.deliver();
        assert(f.model.state().phase == ExternalTemperaturePhase::AwaitEcho);
        assert(!f.model.state().reported_match && !f.model.state().external_reported_match);
        // The retained result describes the last completed transaction, not this new write.
        assert(status().find(match) != string::npos);
        f.echo(); f.report(210);
        if (alternative) f.external_report(210);
        assert(status().find(match) != string::npos);
        f.model.enable(false);
        assert(status().find("last_verification=none") != string::npos);
        f.target.now += 45000; f.arm(); f.target.deliver(); f.echo(); f.report(alternative ? 170 : 200);
        if (alternative) f.external_report(200);
        assert(status().find(match) != string::npos);
        observe(f.model, message(f.model.address(), MessageNumber::ENUM_in_operation_power, 0));
        assert(status().find("fault:unit_off") == 0 && status().find("last_verification=none") != string::npos);
    }
}

int main()
{
    using Test = pair<const char *, void (*)()>;
    const Test tests[] = {
        {"disabled/manual sample/reboot", disabled_and_manual_sample}, {"wire/signed encoding/CRC", wire_and_signed_encoding},
        {"cool echo/report/cadence", cool_echo_then_report}, {"report first/divergence", report_then_echo},
        {"ACK/no retry/no recovery", ack_is_not_acceptance}, {"strict correlation", correlation},
        {"NACK/unsupported/mismatch", rejected_and_unsupported}, {"late echo", late_response},
        {"heating does not follow", heating_does_not_follow}, {"late report", late_report},
        {"invalid measurements", invalid_measurements}, {"freshness/rollover", freshness_and_rollover},
        {"queue expiry/capacity", queue_expiry_and_capacity}, {"send deadline/superseded sample", queued_sample_and_delayed_delivery},
        {"bus/mode/status gates", bus_and_operation_gates}, {"power/mode changes", power_and_mode_changes},
        {"controller conflicts/own echo", controller_conflicts}, {"observation/configuration", observation_and_configuration},
        {"session cancellation/reentrancy", session_cancellation_and_reentrancy},
        {"operating fields precede evidence", operating_fields_before_evidence},
        {"stop/reboot do not claim restoration", stopping_is_not_restoration},
        {"stale after success/no fallback", stale_after_success_has_no_fallback},
        {"cached HA freshness limitation", cached_republication_is_not_physical_freshness},
        {"invalidation/no release packet", invalidation_before_delivery_has_no_release_packet},
        {"opt-in release wire and unverified state", opt_in_release_on_stop},
        {"stale and invalid data release", release_on_stale_and_invalid},
        {"delayed report and independent operating freshness", delayed_report_and_separate_operating_freshness},
        {"release response correlation and timeout", release_response_correlation},
        {"custom local identity rejected", experimental_sender_rejects_custom_local_identity},
        {"release guards and no boot reset", release_guards_and_reboot},
        {"release retry bounded and rollover-safe", release_retry_is_bounded},
        {"release retry opt-in and ACK/NACK/Response suppression", release_retry_only_without_ack_or_response},
        {"late release reply cancels queued retry", release_retry_late_reply_cancels_queued_write},
        {"old release reply ignored after retry transmission", release_retry_ignores_first_reply_after_second_send},
        {"release retry guards and reboot", release_retry_guard_failures_are_terminal},
        {"Lukas raw release frames and debug correlation", release_raw_replay_and_debug_correlation},
        {"Lukas supervised 6753db2 raw transactions (56 writes, 6 releases)", lukas_supervised_log_transactions},
        {"Andreas raw release excerpts (two units, nine frames)", andreas_release_log_transactions},
        {"outdoor burst replay and successful guarded retry", release_retry_ignores_outdoor_burst},
        {"Andreas four CSV fixtures and strict/alternative verification", andreas_csv_snapshots},
        {"alternative requires exact response and subsequent readback", alternative_requires_fresh_notification_and_echo},
        {"alternative valid 4204 and deadline", alternative_requires_valid_4204_and_no_late_evidence},
        {"alternative divergence, queued cancellation and release", alternative_divergence_stops_and_releases},
        {"alternative acknowledgements and operating guards", alternative_acknowledgement_and_operating_guards},
        {"status keeps last completed verification separate from queue", status_retains_last_verification_independently_of_current_transaction},
        {"multiple units/decoder integration", multi_device_and_decoder},
    };
    for (const auto &test : tests) { test.second(); cout << "PASS " << test.first << endl; }
    cout << "PASS " << std::size(tests) << " external temperature regression groups" << endl;
}

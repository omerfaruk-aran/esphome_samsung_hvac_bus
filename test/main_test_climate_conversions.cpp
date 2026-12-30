#include "../components/samsung_ac/conversions.h"
#include <cassert>
#include <iostream>

using namespace esphome;
using namespace esphome::samsung_ac;

int main()
{
    // The default advertised HA Auto mode must produce Samsung's normal Auto (0), not Unknown (-1).
    assert(climatemode_to_mode(climate::CLIMATE_MODE_AUTO) == Mode::Auto);
    assert(climatemode_to_mode(climate::CLIMATE_MODE_HEAT_COOL) == Mode::Auto);
    assert(static_cast<int>(climatemode_to_mode(climate::CLIMATE_MODE_AUTO)) == 0);
    assert(climatemode_to_mode(climate::CLIMATE_MODE_COOL) == Mode::Cool);
    assert(climatemode_to_mode(climate::CLIMATE_MODE_HEAT) == Mode::Heat);
    assert(climatemode_to_mode(climate::CLIMATE_MODE_DRY) == Mode::Dry);
    assert(climatemode_to_mode(climate::CLIMATE_MODE_FAN_ONLY) == Mode::Fan);
    assert(climatemode_to_mode(climate::CLIMATE_MODE_OFF) == Mode::Unknown);
    // The default published mode must match the advertised Auto mode.
    assert(mode_to_climatemode(Mode::Auto) == climate::CLIMATE_MODE_AUTO);
    assert(mode_to_climatemode(Mode::Auto, false) == climate::CLIMATE_MODE_AUTO);
    assert(mode_to_climatemode(Mode::Auto, true) == climate::CLIMATE_MODE_HEAT_COOL);
    assert(mode_to_climatemode(Mode::Heat, true) == climate::CLIMATE_MODE_HEAT);
    assert(mode_to_climatemode(Mode::Cool) == climate::CLIMATE_MODE_COOL);
    assert(!mode_to_climatemode(Mode::Unknown).has_value());
    std::cout << "all climate conversion tests passed" << std::endl;
}

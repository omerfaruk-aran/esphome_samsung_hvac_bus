# NASA real-unit regression captures

Thanks to [riemerio](https://github.com/riemerio) for sharing these anonymized captures and testing the AJ052 installation (see [issue #364](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/364#issuecomment-8287368742)).

The original recordings are from [samsung-windfree-ac-esp32](https://github.com/riemerio/samsung-windfree-ac-esp32/tree/c1d2396ecd687242277c14911e1f2470fd4227a7/logs), published under the MIT License (included in this directory). The contributor replaced serial numbers and MAC addresses with zeros and recalculated affected CRCs. Each fixture retains every complete logged NASA frame, including duplicates and the anonymized CRCs, in capture order. Startup text and non-frame serial bytes are omitted; timestamps and transport timing are not replayed.

| Fixture | Outdoor unit | Indoor units | Complete frames |
|---|---|---|---:|
| aj052-3-indoor.txt | AJ052TXJ3KG/EU | 2 × AR60F12C1AWNEU, 1 × AR60F09C1AWNEU | 499 |
| aj040-2-indoor.txt | AJ040TXJ2KG | 2 × AR60F09C1AWNEU | 243 |

The test runs both captures through the component's `process_data` entry point, checking automatic NASA detection, complete consumption of every frame, source addresses, power-state and setpoint transitions, built-in and raw room temperatures (0x4204 and 0x4203), humidity, outdoor power, cumulative energy, current and voltage callbacks, and the absence of outgoing commands. Expected values come from the notification fields in the original captures, not from a new firmware run. The tests exercise passive reception and decoding; they do not simulate physical HVAC control, long-term stability, or verify a particular model's electrical measurement against a meter.

Run with `sh test/test_nasa.sh` (also invoked by the GitHub Actions tests job).

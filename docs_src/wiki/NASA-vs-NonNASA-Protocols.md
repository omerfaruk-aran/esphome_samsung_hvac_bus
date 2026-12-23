Samsung utilizes two distinct protocols for communication between its HVAC systems: **NASA** and **NonNASA**. These protocols dictate how information is exchanged between indoor and outdoor units. Understanding these protocols can help with troubleshooting and configuring your setup correctly.

## NASA Protocol

The **NASA protocol** is the newer communication standard Samsung uses in its modern HVAC systems. It is designed to be more flexible and capable of transporting more data compared to the older NonNASA protocol. It uses keys and values for each piece of data, allowing a more structured and detailed way to exchange information between units.

For instance, to retrieve room temperature data, you would need to know the specific key and wait for it to be transmitted. This protocol allows more advanced communication between units and supports a wider range of data types such as enums, integers, long values, and byte arrays.

For more technical details, check out the documentation by [Foxhill67](https://wiki.myehs.eu/wiki/NASA_Protocol) which offers an in-depth breakdown of this protocol.

### Key Characteristics:
- **Advanced Key-Value Pairing:** Transports variables using a unique key and associated value.
- **Supports Multiple Data Types:** Allows for the use of Enums, Integers, Longs, and Bytes.
- **More Data Capacity:** Transfers larger and more detailed sets of data.

## NonNASA Protocol

The **NonNASA protocol** is the older standard that Samsung HVAC systems used. It is more basic and primarily designed to transport essential data between the air conditioner units. Although simpler, it still shares some structural characteristics with the NASA protocol, like the usage of start and end bytes for each message.

If you're looking for a more detailed explanation of the NonNASA protocol, take a look at the efforts made by [DannyDeGaspari](https://github.com/DannyDeGaspari/Samsung-HVAC-buscontrol), who has documented the protocol from the wall controller's perspective. What has been worked out about the messages between indoor and outdoor units is collected in the [NonNASA Protocol Notes](NonNASA-Protocol-Notes.md).

### Key Characteristics:
- **Simple Data Transport:** Designed for straightforward communication of basic air conditioner data.
- **Fewer Data Types Supported:** Primarily supports basic values like temperatures, modes, and error codes.
- **Limited Data Capacity:** Transfers fewer types of data compared to NASA.

### Presets on NonNASA units (read-only)

NonNASA indoor units report whether **WindFree**, **Quiet** or **Fast** is active (message `23`, seen on AR09RXWXCWKNEU units). When the matching preset is enabled for the device, the climate entity shows it:

```yaml
capabilities:
  presets:
    windfree: true
    quiet: true
    fast: true
```

- **This is read-only.** No bus command is known that sets these modes on a NonNASA unit. Set them with the remote; the preset follows when the next message `23` arrives (about every 14 seconds on the tested units). Selecting one of these presets in Home Assistant does not change the unit: a warning is logged and the entity returns to the preset the unit really has with its next status message.
- The `name` and `value` configured for a preset are respected. On NonNASA units the `value` is only an identifier, since the unit reports the preset itself and not a number.
- A preset that the unit reports but that is not enabled for the device is shown as no preset, without a warning.
- Only one preset can be shown: WindFree wins over Quiet, Quiet over Fast. The remote's Comfort option sets the same bit as Quiet.
- If the unit stops sending message `23` for 60 seconds, the preset is cleared on the next `20` status message.

### Higher-resolution temperatures on NonNASA units

On supported indoor units, message `2F` reports room, evaporator inlet and evaporator outlet temperatures with 0.1 °C resolution. Valid readings from this message take priority over the whole-degree readings in message `20`.

- If a valid reading for a particular sensor has not arrived for 60 seconds, that sensor falls back to message `20` until valid `2F` data returns.
- Invalid values are ignored independently for each sensor.
- The target temperature still comes from message `20`; units that never send `2F` retain their existing behaviour.

### Power and energy on NonNASA units

NonNASA outdoor units report their power in different messages, and some do not report it at all. The source is chosen with `non_nasa_power_source` (default `auto`):

| Source | What it is |
|---|---|
| `cmd8d` | The power message of units that send one. |
| `cmda5` | The unit's own input power in W, renewed once a minute (seen on an AJ080RCJ4EG multi-split, which never sends `8d`). |
| `cmdf3` | **An estimate**: the inverter current of message `f3` times `non_nasa_mains_voltage` (default 230 V). |

- With `auto` the first of `cmd8d`, `cmda5`, `cmdf3` that the unit sends is used. If that message stops for 3 minutes, the next one takes over; energy keeps counting on the same counter, so nothing is counted twice.
- The `cmdf3` figure is not a measured power. On the AJ080RCJ4EG it matched the unit's own `cmda5` figure within 10 %, but it ignores the power factor and has not been checked against an external meter. Compare it with a meter before you rely on it.
- Some units (seen on a single split with an AR12RXWXCWKNEU indoor unit) send an `8d` that holds the indoor unit's state instead of power, no `a5`, and no voltage in `f3`. `auto` cannot tell that, because `8d` keeps coming: set `non_nasa_power_source: cmdf3` for such a unit.

This page details the compatibility of the ESPHome Samsung HVAC integration with various Samsung air conditioning units and heat pumps. The goal is to provide users with a clear understanding of which models and protocols are supported, and how to check if their units are compatible.

## Supported Devices

The ESPHome Samsung HVAC component supports Samsung units that communicate using dedicated communication wires, typically labeled F1/F2. The component is compatible with units using the **NASA protocol** and **NonNASA protocol**.

### Automatic Model Checker

To identify the protocol used by your Samsung AC unit (NASA, NonNASA, or Other), please use our [Samsung AC Model Checker](https://docs.samsung-hvac.aran.net.tr/wiki/model-checker/).

[![Model Checker](https://github.com/user-attachments/assets/8b237bb5-ebbd-492a-921a-f46f6315fe5e)](https://docs.samsung-hvac.aran.net.tr/wiki/model-checker/)

## Confirmed Working Models

### NASA Protocol

The following Samsung units have been confirmed to work with the NASA protocol:

- AJ080TXJ4KG
- AJ026TN1DKG
- AR24TXHZAWKNEU
- AR24TXFCAWKN
- AR09TXFCAWKNEU
- AC030KNZDCH/AA (CNH30ZDK)
- AE090RNYDEG
- AE090RXEDEG
- AE160JXYDEH/EU
- AR09TXFCAWKNEU
- AR07TXFCAWKNEU
- AR12TSFABWKNCV
- AR12TSFACWKX
- AC071TNHDKG
- AM040BXMDEH/EU (DVM S Eco HP outdoor) with AM056NN1DEHEU and AM022NN1PEHEU 1-way cassettes and an AM022TNVDKH/EU NeoForte wall unit
- AE120MXTPEH (EHS TDM Plus outdoor) with AE260TNWTEH ClimateHub (DHW + underfloor heating) and AE028TNXDEH, AE036TNXDEH and AE056TNXDEH wall units

#### NASA: community-reported passive reception (control not yet verified)

- **AJ052TXJ3KG/EU** with two AR60F12C1AWNEU and one AR60F09C1AWNEU indoor units. In [issue #364](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/364#issuecomment-8280808040), a user reported receiving 499 checksum-valid NASA frames in about 3.5 minutes using ESP32-H2 and an M5Stack ATOMIC RS485 Base (A131), 9600 baud, 8E1, connected at one indoor unit's F1/F2 terminals. Outdoor address `10.00.00` and three indoor addresses `20.00.00`–`20.00.02` were discovered; power state and setpoint changes were observed. The reported system had no MIM-B19N Modbus interface. Raw capture and active control have not yet been independently verified; this is not a confirmation for all installations or adapter combinations.

### NonNASA Protocol

The following Samsung units have been confirmed to work with the NonNASA protocol:

- RJ100F5HXBA
- AJ050NCJ2EG
- AJ080RCJ4EG (multi-split outdoor) with four AR09RXWXCWKNEU wall units

### Non-Compatible Models

The following model is known not to work with this integration due to a lack of communication wires:

- AR12BSEAMWKX

## Community Contributions

Users are encouraged to share their findings and success stories with models not listed above. For confirmed NASA and NonNASA models, refer to the [NASA Protocol Discussion](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/discussions/82) and [NonNASA Protocol Discussion](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/discussions/78). If you successfully set up a model that is not yet confirmed, please contribute to the discussions!

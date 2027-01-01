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

- **AJ052TXJ3KG/EU** with two AR60F12C1AWNEU and one AR60F09C1AWNEU indoor units ([community test, issue #364](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/364#issuecomment-8287368742)). On/off, target temperature and reported-state feedback were tested on all three indoor units; fan speed was tested on one unit and SmartThings updates were observed for two. Tested with ESP32-H2 and M5Stack ATOMIC RS485 Base (A131), 9600 baud, 8E1, connected at one indoor unit's F1/F2 terminals, without MIM-B19N. Outdoor address `10.00.00` and three indoor addresses `20.00.00`–`20.00.02` were discovered. Cooling, dry, swing, WindFree and long-term stability are not yet confirmed by this report. See the [contributor's setup and recordings](https://github.com/riemerio/samsung-windfree-ac-esp32/tree/c1d2396ecd687242277c14911e1f2470fd4227a7).

#### NASA: community-reported passive reception (control not yet verified)

- **AJ040TXJ2KG** with two AR60F09C1AWNEU indoor units: the same contributor shared a 243-frame passive capture. The integration's replay tests accept it, along with all 499 frames from the AJ052TXJ3KG/EU recording. Active control through this integration has not been confirmed for the AJ040TXJ2KG in the cited report.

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

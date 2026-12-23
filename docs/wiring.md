# Wiring the real boards

How to connect the real parts. The simulator shows the same connections, plus parts
that only exist there (such as the CAN monitor).

## What you need

| Part | Sensor box | Display box |
|---|---|---|
| ESP32 DevKit V1 board (30 pins) | 1 | 1 |
| MCP2515 CAN module, **3.3 V type** | 1 | 1 |
| Red LED and 220 Ω resistor (warning light) | 1 | 1 |
| Temperature sensor module with 3 pins (10K thermistor, Beta 3950) | 1 | |
| RGB LED module with built-in resistors (common cathode: it has a GND or − pin) | | 1 |
| Breadboard, jumper wires, USB cable | 1 set | 1 set |

You also need 3 wires between the boxes. Twist the CANH and CANL wires together.

## Check the CAN modules first

- **Voltage:** the module must work completely on 3.3 V, including its transceiver (the
  small chip next to CANH/CANL, for example SN65HVD230). **Do not use the common blue
  modules marked TJA1050 with this wiring.** They need 5 V, and their 5 V signals can
  damage the ESP32.
- **Crystal:** read the number on the metal part of the module. The programs expect 8 MHz
  (8.000). For 16 MHz (16.000), change `MCP_8MHZ` to `MCP_16MHZ` in both
  `src/sensor/main.cpp` and `src/display/main.cpp`. With the wrong value, the boxes
  cannot understand each other.

## Sensor box

![Wiring of the sensor box: the ESP32 connects to the temperature sensor, the warning light and the CAN module](wiring-sensor.svg)

| ESP32 pin | Goes to |
|---|---|
| 3V3 | Temperature sensor VCC, CAN module VCC |
| GND | Temperature sensor GND, CAN module GND, warning light − (short leg) |
| D34 | Temperature sensor OUT |
| D25 | 220 Ω resistor, then warning light + (long leg) |
| D23 | CAN module SI |
| D19 | CAN module SO |
| D18 | CAN module SCK |
| D5 | CAN module CS |

## Display box

![Wiring of the display box: the ESP32 connects to the colored light, the warning light and the CAN module](wiring-display.svg)

| ESP32 pin | Goes to |
|---|---|
| 3V3 | CAN module VCC |
| GND | RGB module GND, CAN module GND, warning light − (short leg) |
| D26 | RGB module R |
| D27 | RGB module B |
| D14 | RGB module G |
| D25 | 220 Ω resistor, then warning light + (long leg) |
| D23 | CAN module SI |
| D19 | CAN module SO |
| D18 | CAN module SCK |
| D5 | CAN module CS |

**Follow the names printed on your parts, not their position in the pictures.** The pin
order differs between modules. Some names differ too:

| In the pictures | Also printed as |
|---|---|
| SI | MOSI, SDI |
| SO | MISO, SDO |
| VCC | 3V3, + |
| GND | − |
| OUT | S, AO |

The INT pin of the CAN module is not used.

## Put it together

1. Unplug both USB cables. Never change wires while a board has power.
2. Put the ESP32 on the breadboard. Connect its 3V3 and GND pins to the long rows at the
   side, so that several parts can share them.
3. Connect the parts of each box, one wire at a time, using the tables above.
4. Connect the two boxes: CANH to CANH, CANL to CANL, and GND to GND. Do not cross CANH
   and CANL.
5. Turn on the 120 Ω end resistor on both CAN modules. It is usually a small jumper, often
   marked J1 or 120R. If a module has none, put a 120 Ω resistor between CANH and CANL.
6. Before plugging in, check that 3V3 and GND do not touch, and that nothing is connected
   to VIN.

## Load the programs

Connect one board at a time, so that each one gets the right program:

    pio run -e sensor -t upload      # with only the sensor box connected
    pio run -e display -t upload     # with only the display box connected

Then power both boxes by USB.

For Arduino Cloud, also change the Wi-Fi name and password in `include/cloud.h`. The name
in the file only works in the simulator.

## Check that it works

1. The colored light is green at room temperature, and both warning lights are off.
2. Connect the sensor box to the computer and run `pio device monitor`. It shows
   `Sending: 24` or similar, twice per second. A few degrees off is normal.
3. Hold the temperature sensor between your fingers. The number must go **up**. If it goes
   down, your module is built the other way around: swap its VCC and GND wires.

| Problem | Check |
|---|---|
| "CAN not found, check wiring" | SI, SO, SCK, CS and power of that box's CAN module |
| Both warning lights are on, and the colored light is off | CANH, CANL and GND between the boxes, the crystal value, the 120 Ω resistors |
| "Sensor fault: check wiring" | The three wires of the temperature sensor |
| The colored light shows the wrong color | R, G and B wires |
| The colored light is on when it should be off | The RGB module is probably common anode, which does not fit this program |

What the warning lights mean is explained in the [README](../README.md#red-error-leds).

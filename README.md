# CAN bus between two ESP32s (Wokwi for VS Code)

![Overview: a sensor box measures the temperature and sends it by cable to a display box, which shows it as a blue, green or red light and tells the sensor box to turn a heater on or off](docs/overview.svg)

## How the boxes decide

Each box asks these questions again and again, from left to right. The first answer
with a downward arrow decides what the light does. If there is none, the result is at
the right end.

**The colored light**

![Colored light: off without a recent temperature, blue at 0 °C or less, red at 40 °C or more, otherwise green](docs/logic-light.svg)

**The heater**

The display box decides, and the sensor box only switches the relay:

| Temperature | Heater |
|---|---|
| At or below the low limit (19 °C) | On |
| Between the limits | Stays as it is |
| At or above the high limit (21 °C) | Off |

To change the limits, see [Heater limits](#heater-limits). The sensor box turns the heater
off by itself in two cases: its temperature sensor is broken, or no command arrived for
2 seconds.

**The warning lights**

![Warning lights: blinking for a problem in the box itself, steady when the other box does not send or answer, otherwise off](docs/logic-warning.svg)

The message chip is the part that sends and receives over the cable (MCP2515).
All details are in [Red error LEDs](#red-error-leds).

## Technical overview

    Temp sensor > ESP32 no. 1 > MCP2515 == CANH/CANL == MCP2515 > ESP32 no. 2 > RGB LED
    Relay       <

- ESP32 no. 1 (sensor node) only measures and switches. It has no temperature limits.
- ESP32 no. 2 (display node) makes all decisions. It replies to each temperature message
  with a heater command.

| CAN message | ID | Data |
|---|---|---|
| Temperature, sensor to display | 0x100 | 2 bytes, whole °C, signed |
| Heater command, display to sensor | 0x101 | 1 byte, 1 = on, 0 = off |

## Heater limits

- Without Arduino Cloud: change `lowTemperature` and `highTemperature` in
  src/display/main.cpp, then build again.
- With Arduino Cloud: change the two variables on a dashboard, while the program runs. The
  cloud values replace the ones in the program each time the node connects. Set both after
  creating the Thing.

The low limit must be below the high limit. Otherwise the heater stays off.

## Run it

1. Open this folder in VS Code and install the two recommended extensions:
   PlatformIO IDE and Wokwi Simulator (version 5.0.0 or newer).
2. Press F1, choose "Wokwi: Request a new License" and follow the steps.
3. Build both programs with the PlatformIO Build button (check mark), or run: pio run
   This is needed once after cloning. The first build downloads the ESP32 tools,
   so it takes longer and needs internet.
4. Press F1 and choose "Wokwi: Start Simulator".

After changing the code, build again. The simulation restarts by itself.

## Files

- src/sensor/main.cpp    program for ESP32 no. 1 (temperature sensor, heater relay)
- src/display/main.cpp   program for ESP32 no. 2 (RGB LED, decisions)
- include/can_protocol.h CAN message format shared by both programs
- include/cloud.h        Arduino Cloud connection, shared by both programs
- include/error_led.h    red error LED, shared by both programs
- diagram.json           the circuit
- wokwi.toml             which program runs on which board
- chips/                 custom chips, already compiled (.wasm)
- chips/canmonitor.*     CAN monitor: shows the latest messages on the bus
- docs/wiring.md         how to connect the real boards, with pictures
- lib/autowp-mcp2515/    CAN library by autowp (MIT license)
- test/                  tests for both programs, with fake hardware in test/fakes/

## Real boards

To build it with real parts, see [Wiring the real boards](docs/wiring.md).

## Tests

The tests run on your computer, without an ESP32 or the simulator. They need a C++
compiler (on a Mac: xcode-select --install). In a PlatformIO terminal, run:

    pio test -e native

Or in VS Code: PlatformIO icon (alien head) > Project Tasks > native > Advanced > Test.
The general Test button skips the tests, because it uses the two ESP32 programs.

GitHub also runs the tests and builds both programs, for each pull request and each
push to main (.github/workflows/build.yml). See the Actions tab on GitHub.

## Red error LEDs

Each node has a red LED on pin D25. (The small red light on the ESP32 board itself
is its power LED, and is always on.)

- Off: no problem found
- Blinking: this node has a fault
- Steady: this node seems fine, but the other side does not answer or send

| Problem | Sensor node | Display node |
|---|---|---|
| Temperature sensor broken | Slow blinking (once per second) | Steady |
| "Stop sending" on the sensor's CAN chip | Fast blinking (twice per second) | Steady |
| "Stop receiving" on the sensor's CAN chip | Fast blinking | Steady |
| "Stop sending" on the display's CAN chip | Steady | Fast blinking |
| "Stop receiving" on the display's CAN chip | Steady | Fast blinking (twice per second) |
| Sensor's CAN chip not found | Fast blinking | Steady |
| Display's CAN chip not found | Steady | Fast blinking |
| Sensor node has no power | Off | Steady |
| Display node has no power | Steady | Off |

The display node only notices that its own chip cannot receive while the sensor is
sending. With both faults at once ("Stop sending" on the sensor's chip too), the bus
is silent and its LED is steady. If only the program of the display node hangs, its CAN chip
still answers, but the commands stop: the sensor node's LED is steady and the heater turns off.

When the display node gets no messages, its RGB LED also turns off (grey).

## Arduino Cloud (optional)

Each node can show its temperature and faults in Arduino Cloud. Without IDs and
keys, the nodes work as usual, without the cloud.

1. In Arduino Cloud, add one ESP32 device per node and save its Device ID and Secret Key.
2. Create one Thing per device with these variables (On change; Read Only,
   except lowTemperature and highTemperature, which are Read & Write):

   | Thing | Integer number | Boolean |
   |---|---|---|
   | Sensor | temperature | sensorFault, canFault, noAnswer, noCommands |
   | Display | temperature, lowTemperature, highTemperature | heating, noMessages, noAnswer, cannotReceive, cannotSend |

3. Copy include/cloud_secrets.example.h to include/cloud_secrets.h and fill in the
   IDs and keys. Git ignores this file: do not share it.
4. Build again and start the simulator. The serial output shows the connection status.

The Wi-Fi name in include/cloud.h is for Wokwi. Change it there for real boards.

## CAN monitor

The CAN Monitor chip listens on CANH/CANL and shows the latest 6 messages, newest
at the top. It never sends or answers, so it does not affect the other nodes.

    CAN MONITOR   LAST 0.0s                  time since the latest message
    OK 124   NAK 95   CRC 0                  totals since the start
         100 2 0018             NAK x95      ID, number of data bytes, data (hex), result
         100 2 0018             OK

- OK: received by another node
- NAK: no node answered, the sender tries again. Retries share one line: x95 = 95 times
- CRC: damaged message
- NO MESSAGES: nothing on the bus for 2 seconds or more

It only understands the simplified messages of chips/mcp2515.chip.c. If you change
the speed or message layout there, change it in chips/canmonitor.chip.c too.

## Simulating CAN faults

While the simulation runs, click an MCP2515 chip and move a slider to 1. Move it
back to 0 to continue. Each chip has its own sliders.

- Stop sending: the chip sends nothing, but still receives and answers messages.
  Try it on the chip of ESP32 no. 1 (the sensor): the CAN monitor shows no new
  messages.
- Stop receiving: the chip ignores all messages and does not answer them, but can
  still send. Try it on the chip of ESP32 no. 2 (the display): the CAN monitor
  shows NAK, because the sensor gets no answer and keeps trying.

In both examples, after about 2 seconds, the RGB LED and the heater relay turn off and the
red LEDs show the fault (see "Red error LEDs"). When you move the slider back,
the old messages that were waiting (up to 3) are sent first, then new ones.

## Tools

| | PlatformIO | Wokwi (VS Code extension) | wokwi-cli |
|---|---|---|---|
| Job | Builds the ESP32 programs | Simulates the circuit and runs the programs on it | Compiles the custom chips |
| Reads | `src/`, `include/`, `lib/` | Built firmware, `chips/*.wasm` | `chips/*.chip.c` |
| Settings | `platformio.ini` | `wokwi.toml`, `diagram.json` | None |
| Produces | Firmware in `.pio/build/` | The running simulation | `chips/*.chip.wasm` |
| Needed | After cloning, and after changing the code | Every time you simulate | Only after changing a chip |

How they connect:

    src/, include/, lib/ > PlatformIO > firmware --+
                                                   +--> Wokwi > simulated circuit
    chips/*.chip.c       > wokwi-cli  > .wasm -----+

## Changing a chip

The .c files in chips/ are the source of the chips. Wokwi runs the compiled
.wasm files, and the PlatformIO Build button does not update them.

1. Install wokwi-cli (once), then open a new terminal:

       curl -L https://wokwi.com/ci/install.sh | sh

2. Edit the .c file, then compile it from the project folder. For example:

       wokwi-cli chip compile chips/rgbbakopanos.chip.c -o chips/rgbbakopanos.chip.wasm

3. Restart the simulator.
4. Commit the .c and .wasm files together.

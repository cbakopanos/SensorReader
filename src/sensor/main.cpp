// ESP32 no. 1: sensor node
// Reads the temperature and sends it as a CAN message
// Switches the heater relay as the display node commands. It makes no decisions itself, but
// turns the heater off if the commands stop or the temperature sensor is broken.
// Red LED: slow blinking = temperature sensor broken, fast blinking = CAN fault in this node,
//          steady = the display node does not answer or send commands

#include <Arduino.h>
#include <SPI.h>
#include <mcp2515.h>
#include "can_protocol.h"                   // message format shared by both nodes
#include "error_led.h"
#include "cloud.h"

const int CS_PIN = 5;                      // MCP2515: SCK 18, SO 19, SI 23, CS 5
const int TEMP_PIN = 34;
const int RELAY_PIN = 26;                  // relay module: HIGH = heater on
const float BETA = 3950;                   // Beta coefficient of the thermistor
const unsigned long SEND_INTERVAL = 500;   // ms between messages
const unsigned long COMMAND_TIMEOUT = 2000; // ms without commands before the heater turns off

MCP2515 can(CS_PIN, 10000000, &SPI);
unsigned long lastSend = 0;
unsigned long lastCommand = 0;
bool heaterCommand = false;                // latest command from the display node
bool canReady = false;                     // false = CAN chip not found
bool sensorFault = false;                  // broken or shorted sensor wire
bool noAnswer = false;                     // messages go out, but no other node answers
bool sendFault = false;                    // message not accepted: the send buffers are full

bool cannotReceive = false;                // the CAN chip hears commands but cannot receive them

// Shown in Arduino Cloud, together with sensorFault and noAnswer
int cloudTemperature = 0;
bool canFault = false;                     // CAN fault in this node
bool noCommands = false;                   // the display node sends no commands

// Converts the sensor reading to °C
int toCelsius(int sensorValue)
{
  float celsius = 1 / (log(1 / (4095.0 / sensorValue - 1)) / BETA + 1.0 / 298.15) - 273.15;
  return round(celsius);
}

void setup()
{
  Serial.begin(115200);
  pinMode(ERROR_LED_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);            // heater off until the first command
  pinMode(RELAY_PIN, OUTPUT);
  SPI.begin();

  can.reset();
  canReady = can.setBitrate(CAN_BITRATE, MCP_8MHZ) == MCP2515::ERROR_OK
          && can.setNormalMode() == MCP2515::ERROR_OK;
  Serial.println(canReady ? "Sensor node: CAN ready" : "Sensor node: CAN not found, check wiring");

  addCloudVariable(cloudTemperature, "temperature");
  addCloudVariable(sensorFault, "sensorFault");
  addCloudVariable(canFault, "canFault");
  addCloudVariable(noAnswer, "noAnswer");
  addCloudVariable(noCommands, "noCommands");
  startCloud(SENSOR_DEVICE_ID, SENSOR_SECRET_KEY);
}

void sendTemperature()
{
  int sensorValue = analogRead(TEMP_PIN);  // 0 to 4095 on the ESP32

  // 0 or 4095 means a broken or shorted wire: send nothing, so the display turns its LED off
  sensorFault = sensorValue == 0 || sensorValue == 4095;
  if (sensorFault)
  {
    Serial.println("Sensor fault: check wiring");
    return;
  }

  int temperature = toCelsius(sensorValue);
  cloudTemperature = temperature;

  struct can_frame message;
  packTemperature(message, temperature);

  // The CAN chip sets this flag when nobody answered our message, or when it could not
  // receive a message from the other node
  bool messageError = can.getInterrupts() & MCP2515::CANINTF_MERRF;
  bool messageWaiting = isMessageWaiting(can);
  if (messageError)
  {
    can.clearMERR();
  }
  noAnswer = messageError && messageWaiting;
  cannotReceive = messageError && !messageWaiting && noCommands;

  sendFault = can.sendMessage(&message) != MCP2515::ERROR_OK;
  if (sendFault)
  {
    Serial.println("Send failed: is the other node connected?");
  }
  else
  {
    Serial.print("Sending: ");
    Serial.println(temperature);
  }
}

// Carries out the commands of the display node
void controlHeater()
{
  struct can_frame message;
  if (can.readMessage(&message) == MCP2515::ERROR_OK && unpackHeater(message, heaterCommand))
  {
    lastCommand = millis();
  }

  noCommands = millis() - lastCommand > COMMAND_TIMEOUT;
  bool heaterOn = heaterCommand && !noCommands && !sensorFault;
  digitalWrite(RELAY_PIN, heaterOn ? HIGH : LOW);
}

ErrorLed findError()
{
  if (sensorFault)
  {
    return ErrorLed::SlowBlink;
  }
  if (canFault)
  {
    return ErrorLed::FastBlink;
  }
  return noAnswer || noCommands ? ErrorLed::Steady : ErrorLed::Off;
}

void loop()
{
  if (millis() - lastSend >= SEND_INTERVAL)
  {
    lastSend = millis();
    sendTemperature();
  }

  controlHeater();

  // sendFault without noAnswer: messages are stuck in our own CAN chip
  canFault = !canReady || (sendFault && !noAnswer) || cannotReceive;
  updateErrorLed(findError());

  delay(10);                               // lets the simulator run faster
}

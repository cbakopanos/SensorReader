// ESP32 no. 2: display node
// Makes all decisions: receives the temperature over CAN, sets the RGB color, and tells the
// sensor node to turn the heater on or off
// blue = cold, green = normal, red = hot, off = no messages
// Red LED: fast blinking = CAN fault in this node (chip not found, or it cannot receive or send),
//          steady = no messages, or the sensor node does not answer

#include <Arduino.h>
#include <SPI.h>
#include <mcp2515.h>
#include "can_protocol.h"                   // message format shared by both nodes
#include "error_led.h"
#include "cloud.h"

const int CS_PIN = 5;                        // MCP2515: SCK 18, SO 19, SI 23, CS 5
const int RED_PIN = 26;
const int BLUE_PIN = 27;
const int GREEN_PIN = 14;
const int COLD_LIMIT = 0;                    // blue at or below this (°C)
const int HOT_LIMIT = 40;                    // red at or above this (°C)
const unsigned long MESSAGE_TIMEOUT = 2000;  // ms without messages before LED off

MCP2515 can(CS_PIN, 10000000, &SPI);
unsigned long lastMessage = 0;
unsigned long lastReceiveError = 0;

// Heater limits in °C, can be changed in Arduino Cloud. These are the values without the cloud.
int lowTemperature = 19;                     // heater on at or below this
int highTemperature = 21;                    // heater off at or above this

bool sendError = false;                      // the latest command was not answered (yet)
bool sendFault = false;                      // command not accepted: the send buffers are full

// Shown in Arduino Cloud
bool heating = false;                        // latest command to the sensor node
bool noAnswer = false;                       // commands go out, but the sensor node does not answer
bool cannotSend = false;                     // commands are stuck in our own CAN chip
int cloudTemperature = 0;
bool noMessages = false;
bool cannotReceive = false;                  // the CAN chip hears messages but cannot receive them
bool canReady = false;                       // false = CAN chip not found

// Turns each color of the RGB module on (HIGH) or off (LOW)
void setColor(int red, int green, int blue)
{
  digitalWrite(RED_PIN, red);
  digitalWrite(GREEN_PIN, green);
  digitalWrite(BLUE_PIN, blue);
}

void showTemperature(int temperature)
{
  if (temperature <= COLD_LIMIT)
  {
    setColor(LOW, LOW, HIGH);                // 0 or less: blue
  }
  else if (temperature >= HOT_LIMIT)
  {
    setColor(HIGH, LOW, LOW);                // 40 or more: red
  }
  else
  {
    setColor(LOW, HIGH, LOW);                // in between: green
  }
}

// Decides if the heater must be on. Between the two limits it stays as it is, so the relay
// does not switch all the time.
void decideHeating(int temperature)
{
  if (lowTemperature >= highTemperature || temperature >= highTemperature)
  {
    heating = false;                         // warm enough, or the limits make no sense
  }
  else if (temperature <= lowTemperature)
  {
    heating = true;
  }
}

void sendHeaterCommand()
{
  struct can_frame message;
  packHeater(message, heating);

  noAnswer = sendError;                      // result of the commands before this one
  sendError = false;
  sendFault = can.sendMessage(&message) != MCP2515::ERROR_OK;
  cannotSend = sendFault && !noAnswer;
  Serial.println(heating ? "Heater: on" : "Heater: off");
}

void setup()
{
  Serial.begin(115200);
  pinMode(RED_PIN, OUTPUT);
  pinMode(GREEN_PIN, OUTPUT);
  pinMode(ERROR_LED_PIN, OUTPUT);
  pinMode(BLUE_PIN, OUTPUT);
  SPI.begin();

  can.reset();
  canReady = can.setBitrate(CAN_BITRATE, MCP_8MHZ) == MCP2515::ERROR_OK
          && can.setNormalMode() == MCP2515::ERROR_OK;
  Serial.println(canReady ? "Display node: CAN ready" : "Display node: CAN not found, check wiring");

  addCloudVariable(cloudTemperature, "temperature");
  addCloudVariable(noMessages, "noMessages");
  addCloudVariable(cannotReceive, "cannotReceive");
  addCloudVariable(heating, "heating");
  addCloudVariable(noAnswer, "noAnswer");
  addCloudVariable(cannotSend, "cannotSend");
  addCloudSetting(lowTemperature, "lowTemperature");
  addCloudSetting(highTemperature, "highTemperature");
  startCloud(DISPLAY_DEVICE_ID, DISPLAY_SECRET_KEY);
}

void loop()
{
  struct can_frame message;
  int temperature;

  if (can.readMessage(&message) == MCP2515::ERROR_OK && unpackTemperature(message, temperature))
  {
    lastMessage = millis();
    Serial.print("Received: ");
    Serial.println(temperature);
    showTemperature(temperature);
    cloudTemperature = temperature;
    decideHeating(temperature);
    sendHeaterCommand();
  }

  // The CAN chip sets this flag when nobody answers our command, or when it hears a message
  // but cannot receive it
  if (can.getInterrupts() & MCP2515::CANINTF_MERRF)
  {
    can.clearMERR();
    if (isMessageWaiting(can))
    {
      sendError = true;
    }
    else
    {
      lastReceiveError = millis();
    }
  }

  noMessages = millis() - lastMessage > MESSAGE_TIMEOUT;
  if (noMessages)
  {
    setColor(LOW, LOW, LOW);                 // no messages: LED off
    heating = false;                         // the sensor node turns the heater off by itself
  }

  cannotReceive = noMessages && millis() - lastReceiveError <= MESSAGE_TIMEOUT;
  if (!canReady || cannotReceive || cannotSend)
  {
    updateErrorLed(ErrorLed::FastBlink);
  }
  else
  {
    updateErrorLed(noMessages || noAnswer ? ErrorLed::Steady : ErrorLed::Off);
  }

  delay(10);                                 // lets the simulator run faster
}

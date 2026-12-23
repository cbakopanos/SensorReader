// ESP32 no. 2: display node
// Receives the temperature over CAN and sets the RGB color
// blue = cold, green = normal, red = hot, off = no messages
// Red LED: fast blinking = CAN fault in this node (chip not found, or it cannot receive),
//          steady = no messages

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

// Shown in Arduino Cloud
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
  }

  // The CAN chip sets this flag when it hears a message but cannot receive it
  if (can.getInterrupts() & MCP2515::CANINTF_MERRF)
  {
    can.clearMERR();
    lastReceiveError = millis();
  }

  noMessages = millis() - lastMessage > MESSAGE_TIMEOUT;
  if (noMessages)
  {
    setColor(LOW, LOW, LOW);                 // no messages: LED off
  }

  cannotReceive = noMessages && millis() - lastReceiveError <= MESSAGE_TIMEOUT;
  if (!canReady || cannotReceive)
  {
    updateErrorLed(ErrorLed::FastBlink);
  }
  else
  {
    updateErrorLed(noMessages ? ErrorLed::Steady : ErrorLed::Off);
  }

  delay(10);                                 // lets the simulator run faster
}

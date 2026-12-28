// CAN protocol shared by the sensor node and the display node
// Change it here only, then build both programs again

#pragma once

#include <mcp2515.h>

const CAN_SPEED CAN_BITRATE = CAN_125KBPS;   // both nodes must use the same speed

// Temperature message: 2 bytes, whole °C, signed, high byte first
const canid_t TEMP_MESSAGE_ID = 0x100;
const uint8_t TEMP_MESSAGE_LENGTH = 2;

// Heater command: 1 byte, 1 = on, 0 = off. The display node sends it as the reply to each
// temperature message, so the two nodes do not send at the same time.
const canid_t HEATER_MESSAGE_ID = 0x101;
const uint8_t HEATER_MESSAGE_LENGTH = 1;

// Sensor node: puts the temperature into a message
inline void packTemperature(struct can_frame &message, int temperature)
{
  message.can_id = TEMP_MESSAGE_ID;
  message.can_dlc = TEMP_MESSAGE_LENGTH;
  message.data[0] = (temperature >> 8) & 0xFF;
  message.data[1] = temperature & 0xFF;
}

// Display node: reads the temperature, returns false if it is a different message
inline bool unpackTemperature(const struct can_frame &message, int &temperature)
{
  if (message.can_id != TEMP_MESSAGE_ID || message.can_dlc != TEMP_MESSAGE_LENGTH)
  {
    return false;
  }
  temperature = (int16_t)((message.data[0] << 8) | message.data[1]);
  return true;
}

// Display node: puts the heater command into a message
inline void packHeater(struct can_frame &message, bool on)
{
  message.can_id = HEATER_MESSAGE_ID;
  message.can_dlc = HEATER_MESSAGE_LENGTH;
  message.data[0] = on ? 1 : 0;
}

// Sensor node: reads the heater command, returns false if it is a different message
inline bool unpackHeater(const struct can_frame &message, bool &on)
{
  if (message.can_id != HEATER_MESSAGE_ID || message.can_dlc != HEATER_MESSAGE_LENGTH)
  {
    return false;
  }
  on = message.data[0] == 1;
  return true;
}

// True while a message of this node is still waiting in its CAN chip (not sent, or not answered).
// It tells whether an error flag is about our own message or about one from the other node.
inline bool isMessageWaiting(MCP2515 &can)
{
  const uint8_t WAITING_BITS = 0x54;         // one bit for each of the 3 send buffers
  return can.getStatus() & WAITING_BITS;
}

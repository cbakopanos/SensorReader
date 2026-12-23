// CAN protocol shared by the sensor node and the display node
// Change it here only, then build both programs again

#pragma once

#include <mcp2515.h>

const CAN_SPEED CAN_BITRATE = CAN_125KBPS;   // both nodes must use the same speed

// Temperature message: 2 bytes, whole °C, signed, high byte first
const canid_t TEMP_MESSAGE_ID = 0x100;
const uint8_t TEMP_MESSAGE_LENGTH = 2;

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

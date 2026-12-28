// Fake CAN chip: the real mcp2515.h, with simple functions instead of the real mcp2515.cpp

#pragma once

#include <mcp2515.h>

// The tests set and read these values
struct FakeCan
{
  MCP2515::ERROR setupResult = MCP2515::ERROR_OK;   // anything else = CAN chip not found
  MCP2515::ERROR sendResult = MCP2515::ERROR_OK;
  bool messageError = false;                        // the MERRF flag of the chip
  bool messageWaiting = false;                      // true = a sent message was not answered yet
  int sentCount = 0;
  can_frame sent = {};                              // latest message sent
  bool hasMessage = false;                          // true = "received" is waiting to be read
  can_frame received = {};
};
inline FakeCan fakeCan;

MCP2515::MCP2515(const uint8_t, const uint32_t, SPIClass *) {}
MCP2515::ERROR MCP2515::reset() { return ERROR_OK; }
MCP2515::ERROR MCP2515::setBitrate(const CAN_SPEED, const CAN_CLOCK) { return fakeCan.setupResult; }
MCP2515::ERROR MCP2515::setNormalMode() { return fakeCan.setupResult; }
uint8_t MCP2515::getInterrupts() { return fakeCan.messageError ? CANINTF_MERRF : 0; }
uint8_t MCP2515::getStatus() { return fakeCan.messageWaiting ? 0x04 : 0; }
void MCP2515::clearMERR() { fakeCan.messageError = false; }

MCP2515::ERROR MCP2515::sendMessage(const struct can_frame *frame)
{
  if (fakeCan.sendResult == ERROR_OK)
  {
    fakeCan.sent = *frame;
    fakeCan.sentCount++;
  }
  return fakeCan.sendResult;
}

MCP2515::ERROR MCP2515::readMessage(struct can_frame *frame)
{
  if (!fakeCan.hasMessage)
  {
    return ERROR_NOMSG;
  }
  *frame = fakeCan.received;
  fakeCan.hasMessage = false;
  return ERROR_OK;
}

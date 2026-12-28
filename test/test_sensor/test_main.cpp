// Tests for the sensor node (src/sensor/main.cpp)

#include <unity.h>
#include "fake_can.h"
#include "../../src/sensor/main.cpp"

const int VALUE_25_C = 2048;               // sensor reading at 25 °C

// Runs before each test: a node that just started, at 25 °C, without faults
void setUp()
{
  fakeCan = FakeCan();
  fakeMillis = 0;
  fakeAnalogValue = VALUE_25_C;
  lastSend = lastCommand = 0;
  heaterCommand = noCommands = cannotReceive = false;
  sensorFault = noAnswer = sendFault = canFault = false;
  setup();
}

void tearDown() {}

// Runs loop() once, at the moment when the next message is due
void loopAtNextSend()
{
  fakeMillis = lastSend + SEND_INTERVAL;
  loop();
}

int sentTemperature()
{
  int temperature = -999;
  TEST_ASSERT_TRUE(unpackTemperature(fakeCan.sent, temperature));
  return temperature;
}

void test_converts_reading_to_celsius()
{
  TEST_ASSERT_EQUAL(25, toCelsius(VALUE_25_C));
  TEST_ASSERT_EQUAL(0, toCelsius(3156));
  TEST_ASSERT_EQUAL(40, toCelsius(1419));
  TEST_ASSERT_EQUAL(-10, toCelsius(3495));
}

void test_sends_temperature()
{
  loopAtNextSend();
  TEST_ASSERT_EQUAL(1, fakeCan.sentCount);
  TEST_ASSERT_EQUAL(25, sentTemperature());
  TEST_ASSERT_EQUAL(ErrorLed::Off, findError());
}

void test_sends_negative_temperature()
{
  fakeAnalogValue = 3495;
  loopAtNextSend();
  TEST_ASSERT_EQUAL(-10, sentTemperature());
}

void test_waits_between_messages()
{
  fakeMillis = SEND_INTERVAL - 1;
  loop();
  TEST_ASSERT_EQUAL(0, fakeCan.sentCount);

  fakeMillis = SEND_INTERVAL;
  loop();
  loop();                                  // too early for a second message
  TEST_ASSERT_EQUAL(1, fakeCan.sentCount);
}

void test_broken_sensor_sends_nothing()
{
  const int brokenValues[] = {0, 4095};
  for (int value : brokenValues)
  {
    fakeAnalogValue = value;
    loopAtNextSend();
    TEST_ASSERT_EQUAL(0, fakeCan.sentCount);
    TEST_ASSERT_EQUAL(ErrorLed::SlowBlink, findError());
  }
}

void test_no_answer_is_steady_until_answered()
{
  fakeCan.messageError = fakeCan.messageWaiting = true;
  loopAtNextSend();
  TEST_ASSERT_EQUAL(ErrorLed::Steady, findError());
  TEST_ASSERT_EQUAL(HIGH, fakePins[ERROR_LED_PIN]);

  fakeCan.messageWaiting = false;
  loopAtNextSend();                        // the flag was cleared and did not come back
  TEST_ASSERT_EQUAL(ErrorLed::Off, findError());
  TEST_ASSERT_EQUAL(LOW, fakePins[ERROR_LED_PIN]);
}

void test_full_buffers_are_a_can_fault()
{
  fakeCan.sendResult = MCP2515::ERROR_ALLTXBUSY;
  loopAtNextSend();
  TEST_ASSERT_EQUAL(ErrorLed::FastBlink, findError());
}

void test_full_buffers_without_answer_are_not_a_can_fault()
{
  fakeCan.sendResult = MCP2515::ERROR_ALLTXBUSY;
  fakeCan.messageError = fakeCan.messageWaiting = true;
  loopAtNextSend();
  TEST_ASSERT_EQUAL(ErrorLed::Steady, findError());
}

void test_missing_can_chip_is_a_can_fault()
{
  fakeCan.setupResult = MCP2515::ERROR_FAIL;
  setup();
  loop();
  TEST_ASSERT_EQUAL(ErrorLed::FastBlink, findError());
}

// Runs loop() once with a new command from the display node
void receiveCommand(bool on)
{
  packHeater(fakeCan.received, on);
  fakeCan.hasMessage = true;
  loop();
}

void test_relay_follows_commands()
{
  TEST_ASSERT_EQUAL(LOW, fakePins[RELAY_PIN]);
  receiveCommand(true);
  TEST_ASSERT_EQUAL(HIGH, fakePins[RELAY_PIN]);
  receiveCommand(false);
  TEST_ASSERT_EQUAL(LOW, fakePins[RELAY_PIN]);
}

void test_relay_ignores_other_messages()
{
  packTemperature(fakeCan.received, 257);  // both data bytes are 1
  fakeCan.hasMessage = true;
  loop();
  TEST_ASSERT_EQUAL(LOW, fakePins[RELAY_PIN]);
}

void test_relay_turns_off_without_commands()
{
  receiveCommand(true);
  fakeMillis = lastCommand + COMMAND_TIMEOUT;
  loop();
  TEST_ASSERT_EQUAL(HIGH, fakePins[RELAY_PIN]);   // not yet

  fakeMillis = lastCommand + COMMAND_TIMEOUT + 1;
  loop();
  TEST_ASSERT_EQUAL(LOW, fakePins[RELAY_PIN]);
  TEST_ASSERT_EQUAL(ErrorLed::Steady, findError());

  receiveCommand(true);
  TEST_ASSERT_EQUAL(HIGH, fakePins[RELAY_PIN]);
  TEST_ASSERT_EQUAL(ErrorLed::Off, findError());
}

void test_relay_turns_off_when_sensor_breaks()
{
  receiveCommand(true);
  fakeAnalogValue = 4095;
  loopAtNextSend();
  TEST_ASSERT_EQUAL(LOW, fakePins[RELAY_PIN]);
  receiveCommand(true);                    // even if it is told to turn on
  TEST_ASSERT_EQUAL(LOW, fakePins[RELAY_PIN]);
}

void test_cannot_receive_commands_is_a_can_fault()
{
  fakeMillis = COMMAND_TIMEOUT + 1;
  loop();
  fakeCan.messageError = true;             // not about our own message: none is waiting
  loopAtNextSend();
  TEST_ASSERT_EQUAL(ErrorLed::FastBlink, findError());
}

int main()
{
  UNITY_BEGIN();
  RUN_TEST(test_converts_reading_to_celsius);
  RUN_TEST(test_sends_temperature);
  RUN_TEST(test_sends_negative_temperature);
  RUN_TEST(test_waits_between_messages);
  RUN_TEST(test_broken_sensor_sends_nothing);
  RUN_TEST(test_no_answer_is_steady_until_answered);
  RUN_TEST(test_full_buffers_are_a_can_fault);
  RUN_TEST(test_full_buffers_without_answer_are_not_a_can_fault);
  RUN_TEST(test_missing_can_chip_is_a_can_fault);
  RUN_TEST(test_relay_follows_commands);
  RUN_TEST(test_relay_ignores_other_messages);
  RUN_TEST(test_relay_turns_off_without_commands);
  RUN_TEST(test_relay_turns_off_when_sensor_breaks);
  RUN_TEST(test_cannot_receive_commands_is_a_can_fault);
  return UNITY_END();
}

// Tests for the display node (src/display/main.cpp)

#include <unity.h>
#include "fake_can.h"
#include "../../src/display/main.cpp"

// Runs before each test: a node that just started, without faults
void setUp()
{
  fakeCan = FakeCan();
  fakeMillis = 0;
  lastMessage = lastReceiveError = 0;
  cloudTemperature = 0;
  noMessages = cannotReceive = false;
  heating = sendError = sendFault = noAnswer = cannotSend = false;
  lowTemperature = 19;
  highTemperature = 21;
  setColor(LOW, LOW, LOW);
  setup();
}

void tearDown() {}

// Runs loop() once with a new temperature message
void receive(int temperature)
{
  packTemperature(fakeCan.received, temperature);
  fakeCan.hasMessage = true;
  loop();
}

void assertColor(int red, int green, int blue)
{
  TEST_ASSERT_EQUAL_MESSAGE(red, fakePins[RED_PIN], "red");
  TEST_ASSERT_EQUAL_MESSAGE(green, fakePins[GREEN_PIN], "green");
  TEST_ASSERT_EQUAL_MESSAGE(blue, fakePins[BLUE_PIN], "blue");
}

void test_cold_is_blue()
{
  receive(0);
  assertColor(LOW, LOW, HIGH);
  receive(-10);
  assertColor(LOW, LOW, HIGH);
  TEST_ASSERT_EQUAL(-10, cloudTemperature);
}

void test_normal_is_green()
{
  receive(1);
  assertColor(LOW, HIGH, LOW);
  receive(39);
  assertColor(LOW, HIGH, LOW);
}

void test_hot_is_red()
{
  receive(40);
  assertColor(HIGH, LOW, LOW);
}

void test_ignores_other_messages()
{
  receive(25);
  packTemperature(fakeCan.received, 50);
  fakeCan.received.can_id = TEMP_MESSAGE_ID + 1;
  fakeCan.hasMessage = true;
  loop();
  assertColor(LOW, HIGH, LOW);             // still green
  TEST_ASSERT_EQUAL(25, cloudTemperature);
}

void test_no_messages_turns_color_off()
{
  receive(25);
  fakeMillis = lastMessage + MESSAGE_TIMEOUT;
  loop();
  assertColor(LOW, HIGH, LOW);             // not yet
  TEST_ASSERT_EQUAL(LOW, fakePins[ERROR_LED_PIN]);

  fakeMillis = lastMessage + MESSAGE_TIMEOUT + 1;
  loop();
  assertColor(LOW, LOW, LOW);
  TEST_ASSERT_TRUE(noMessages);
  TEST_ASSERT_FALSE(cannotReceive);
  TEST_ASSERT_EQUAL(HIGH, fakePins[ERROR_LED_PIN]);
}

void test_recovers_when_messages_return()
{
  fakeMillis = MESSAGE_TIMEOUT + 1;
  loop();
  TEST_ASSERT_TRUE(noMessages);

  receive(25);
  TEST_ASSERT_FALSE(noMessages);
  assertColor(LOW, HIGH, LOW);
  TEST_ASSERT_EQUAL(LOW, fakePins[ERROR_LED_PIN]);
}

// Fast blinking: on in the first half of each blink, off in the second half
void assertFastBlink()
{
  fakeMillis = 10 * FAST_BLINK;
  loop();
  TEST_ASSERT_EQUAL(HIGH, fakePins[ERROR_LED_PIN]);
  fakeMillis = 10 * FAST_BLINK + FAST_BLINK / 2;
  loop();
  TEST_ASSERT_EQUAL(LOW, fakePins[ERROR_LED_PIN]);
}

void test_cannot_receive_blinks_fast()
{
  fakeMillis = 9 * FAST_BLINK;             // long after the message timeout
  fakeCan.messageError = true;
  loop();
  TEST_ASSERT_TRUE(cannotReceive);
  assertFastBlink();
}

void test_missing_can_chip_blinks_fast()
{
  fakeCan.setupResult = MCP2515::ERROR_FAIL;
  setup();
  assertFastBlink();
}

// The heater command that was sent as the reply to the latest temperature
bool sentCommand()
{
  bool on = false;
  TEST_ASSERT_TRUE(unpackHeater(fakeCan.sent, on));
  return on;
}

void test_heater_switches_at_the_limits()
{
  receive(20);
  TEST_ASSERT_FALSE(sentCommand());        // between the limits: stays off
  receive(19);
  TEST_ASSERT_TRUE(sentCommand());
  receive(20);
  TEST_ASSERT_TRUE(sentCommand());         // between the limits: stays on
  receive(21);
  TEST_ASSERT_FALSE(sentCommand());
  TEST_ASSERT_EQUAL(4, fakeCan.sentCount); // one command for each temperature
}

void test_heater_limits_can_be_changed()
{
  receive(10);
  TEST_ASSERT_TRUE(sentCommand());
  lowTemperature = 5;
  highTemperature = 8;
  receive(10);
  TEST_ASSERT_FALSE(sentCommand());
  receive(5);
  TEST_ASSERT_TRUE(sentCommand());
}

void test_wrong_limits_turn_heater_off()
{
  receive(10);
  lowTemperature = highTemperature = 21;
  receive(10);
  TEST_ASSERT_FALSE(sentCommand());
}

void test_no_messages_sends_no_commands()
{
  receive(10);
  fakeMillis = lastMessage + MESSAGE_TIMEOUT + 1;
  loop();
  TEST_ASSERT_EQUAL(1, fakeCan.sentCount);
  TEST_ASSERT_FALSE(heating);
}

void test_unanswered_command_is_steady()
{
  receive(25);
  fakeCan.messageError = fakeCan.messageWaiting = true;
  loop();
  receive(25);
  TEST_ASSERT_TRUE(noAnswer);
  TEST_ASSERT_EQUAL(HIGH, fakePins[ERROR_LED_PIN]);
}

void test_unanswered_command_is_not_a_receive_fault()
{
  receive(25);                             // then the sensor node loses its power
  fakeMillis = lastMessage + MESSAGE_TIMEOUT + 1;
  fakeCan.messageError = fakeCan.messageWaiting = true;
  loop();
  TEST_ASSERT_TRUE(noMessages);
  TEST_ASSERT_FALSE(cannotReceive);
}

void test_stuck_commands_blink_fast()
{
  fakeCan.sendResult = MCP2515::ERROR_ALLTXBUSY;
  receive(25);
  TEST_ASSERT_TRUE(cannotSend);
  assertFastBlink();
}

int main()
{
  UNITY_BEGIN();
  RUN_TEST(test_cold_is_blue);
  RUN_TEST(test_normal_is_green);
  RUN_TEST(test_hot_is_red);
  RUN_TEST(test_ignores_other_messages);
  RUN_TEST(test_no_messages_turns_color_off);
  RUN_TEST(test_recovers_when_messages_return);
  RUN_TEST(test_cannot_receive_blinks_fast);
  RUN_TEST(test_missing_can_chip_blinks_fast);
  RUN_TEST(test_heater_switches_at_the_limits);
  RUN_TEST(test_heater_limits_can_be_changed);
  RUN_TEST(test_wrong_limits_turn_heater_off);
  RUN_TEST(test_no_messages_sends_no_commands);
  RUN_TEST(test_unanswered_command_is_steady);
  RUN_TEST(test_unanswered_command_is_not_a_receive_fault);
  RUN_TEST(test_stuck_commands_blink_fast);
  return UNITY_END();
}

// Fake Arduino Cloud: does nothing

#pragma once

enum class Permission { Read };
const int DBG_INFO = 0;
inline void setDebugMessageLevel(int) {}

struct FakeProperty
{
  void publishOnChange(float) {}
};

struct FakeCloud
{
  template <typename Connection> void begin(Connection &, bool) {}
  void update() {}
  void setBoardId(const char *) {}
  void setSecretDeviceKey(const char *) {}
  template <typename T> FakeProperty addPropertyReal(T &, const char *, Permission) { return {}; }
};
inline FakeCloud ArduinoCloud;

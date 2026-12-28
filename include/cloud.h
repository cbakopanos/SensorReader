// Arduino Cloud connection, shared by both nodes
// It runs as a separate task on the other processor core, so a slow or missing
// internet connection does not disturb the CAN messages and the LEDs.

#pragma once

#include <Arduino.h>
#include <ArduinoIoTCloud.h>
#include <Arduino_ConnectionHandler.h>

#if __has_include("cloud_secrets.h")
#include "cloud_secrets.h"
#else
#include "cloud_secrets.example.h"           // empty IDs: runs without Arduino Cloud
#endif

const char WIFI_NAME[] = "Wokwi-GUEST";      // the simulated Wi-Fi of Wokwi, no password
const char WIFI_PASSWORD[] = "";

inline void cloudTask(void *)
{
  static WiFiConnectionHandler connection(WIFI_NAME, WIFI_PASSWORD);
  ArduinoCloud.begin(connection, false);     // false = no watchdog restart when offline
  setDebugMessageLevel(DBG_INFO);            // shows the connection status on serial
  while (true)
  {
    ArduinoCloud.update();
    delay(100);
  }
}

// Shows a variable in Arduino Cloud. The name must be the same as in the Thing.
template <typename T>
void addCloudVariable(T &variable, const char *name)
{
  ArduinoCloud.addPropertyReal(variable, name, Permission::Read).publishOnChange(0);
}

// Lets Arduino Cloud change a variable too. After a restart, the value saved in the cloud is used.
template <typename T>
void addCloudSetting(T &variable, const char *name)
{
  ArduinoCloud.addPropertyReal(variable, name, Permission::ReadWrite).publishOnChange(0).onSync(onForceCloudSync);
}

// Call this at the end of setup(), after addCloudVariable() and addCloudSetting()
inline void startCloud(const char *deviceId, const char *secretKey)
{
  if (strlen(deviceId) == 0)
  {
    Serial.println("Arduino Cloud: no device ID, running without it");
    return;
  }
  ArduinoCloud.setBoardId(deviceId);
  ArduinoCloud.setSecretDeviceKey(secretKey);
  xTaskCreatePinnedToCore(cloudTask, "cloud", 16384, nullptr, 1, nullptr, 0);
}

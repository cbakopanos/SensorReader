// Fake SPI bus: does nothing

#pragma once

struct SPIClass
{
  void begin() {}
};
inline SPIClass SPI;

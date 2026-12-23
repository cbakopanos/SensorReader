// RGB LED module with built-in resistors (common cathode)
// A HIGH signal on R, G or B turns that color on.

#include "wokwi-api.h"
#include <stdlib.h>

#define MAX_WIDTH 128

typedef struct {
  pin_t red;
  pin_t green;
  pin_t blue;
  buffer_t screen;
  uint32_t width;
  uint32_t height;
} chip_state_t;

// Draws the LED as a round dot in its current color
static void draw_led(chip_state_t *chip) {
  uint8_t r = pin_read(chip->red) ? 255 : 0;
  uint8_t g = pin_read(chip->green) ? 255 : 0;
  uint8_t b = pin_read(chip->blue) ? 255 : 0;

  // Show gray when the LED is off
  if (!r && !g && !b) {
    r = g = b = 90;
  }

  uint8_t row[MAX_WIDTH * 4];
  int width = chip->width;
  int height = chip->height;
  int size = width < height ? width : height;
  int radius = size / 2 - 2;

  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      int dx = x - width / 2;
      int dy = y - height / 2;
      bool inside = dx * dx + dy * dy <= radius * radius;

      row[x * 4 + 0] = inside ? r : 20;
      row[x * 4 + 1] = inside ? g : 20;
      row[x * 4 + 2] = inside ? b : 20;
      row[x * 4 + 3] = 255;
    }
    buffer_write(chip->screen, y * width * 4, row, width * 4);
  }
}

// Runs every time R, G or B changes
static void on_pin_change(void *user_data, pin_t pin, uint32_t value) {
  draw_led((chip_state_t *)user_data);
}

void chip_init(void) {
  chip_state_t *chip = malloc(sizeof(chip_state_t));

  pin_init("GND", INPUT);
  chip->red = pin_init("R", INPUT_PULLDOWN);
  chip->green = pin_init("G", INPUT_PULLDOWN);
  chip->blue = pin_init("B", INPUT_PULLDOWN);

  chip->screen = framebuffer_init(&chip->width, &chip->height);
  if (chip->width > MAX_WIDTH) {
    chip->width = MAX_WIDTH;
  }

  const pin_watch_config_t watch = {
    .edge = BOTH,
    .pin_change = on_pin_change,
    .user_data = chip,
  };
  pin_watch(chip->red, &watch);
  pin_watch(chip->green, &watch);
  pin_watch(chip->blue, &watch);

  draw_led(chip);
}

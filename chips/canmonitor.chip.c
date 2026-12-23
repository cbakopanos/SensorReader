// CAN bus monitor for Wokwi: shows the latest messages on a small screen.
// It only listens. It never sends, and never answers (ACK) a message.
//
// It reads the simplified frames of mcp2515.chip.c (fixed 125 kbps), so
// BIT_NS, the frame layout and crc16 must be the same in both files.
//
// Each line shows: ID, number of data bytes, data, result (all numbers in hex)
//   OK  = received by another node
//   NAK = no node answered
//   CRC = damaged message
// Retries of an unanswered message share one line, with a counter (x95).

#include "wokwi-api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BIT_NS 8000         // one bit at 125 kbps

#define MAX_WIDTH   228
#define LINE_HEIGHT 10
#define CHAR_WIDTH  6
#define LINES       6       // messages on the screen
#define LINE_CHARS  40
#define FIRST_LINE  24      // top of the first message, in pixels

#define REFRESH_NS  100000000ULL    // draw the screen every 100 ms
#define SILENCE_NS  2000000000ULL   // warn after 2 s without messages

#define WHITE 0xFFFFFF
#define GREEN 0x40E060
#define RED   0xFF5050

typedef enum { OK, NAK, CRC } result_t;
static const char *const RESULT_NAMES[] = { "OK", "NAK", "CRC" };

typedef struct {
  char text[LINE_CHARS];
  unsigned id;
  result_t result;
  unsigned repeats;         // 0 = empty line
} line_t;

typedef struct {
  pin_t canl;
  timer_t timer;
  timer_t screen_timer;
  buffer_t screen;
  uint32_t width;
  uint32_t height;

  // Message being received
  bool receiving;
  uint8_t frame[15];        // 5 header bytes + up to 8 data bytes + 2 CRC bytes
  int bit;
  int total_bits;
  uint64_t next_time;

  // Messages on the screen, newest first
  line_t lines[LINES];
  bool lines_changed;
  unsigned totals[3];       // number of OK, NAK and CRC messages
  uint64_t last_message;    // time of the latest message
} chip_state_t;

// ---------- Screen ----------

// 5x7 font: 5 columns per character, lowest bit = top pixel
static const uint8_t DIGITS[10][5] = {
  {0x3E, 0x51, 0x49, 0x45, 0x3E}, {0x00, 0x42, 0x7F, 0x40, 0x00},
  {0x42, 0x61, 0x51, 0x49, 0x46}, {0x21, 0x41, 0x45, 0x4B, 0x31},
  {0x18, 0x14, 0x12, 0x7F, 0x10}, {0x27, 0x45, 0x45, 0x45, 0x39},
  {0x3C, 0x4A, 0x49, 0x49, 0x30}, {0x01, 0x71, 0x09, 0x05, 0x03},
  {0x36, 0x49, 0x49, 0x49, 0x36}, {0x06, 0x49, 0x49, 0x29, 0x1E},
};

static const uint8_t LETTERS[26][5] = {
  {0x7E, 0x11, 0x11, 0x11, 0x7E}, {0x7F, 0x49, 0x49, 0x49, 0x36},   // A B
  {0x3E, 0x41, 0x41, 0x41, 0x22}, {0x7F, 0x41, 0x41, 0x22, 0x1C},   // C D
  {0x7F, 0x49, 0x49, 0x49, 0x41}, {0x7F, 0x09, 0x09, 0x09, 0x01},   // E F
  {0x3E, 0x41, 0x49, 0x49, 0x7A}, {0x7F, 0x08, 0x08, 0x08, 0x7F},   // G H
  {0x00, 0x41, 0x7F, 0x41, 0x00}, {0x20, 0x40, 0x41, 0x3F, 0x01},   // I J
  {0x7F, 0x08, 0x14, 0x22, 0x41}, {0x7F, 0x40, 0x40, 0x40, 0x40},   // K L
  {0x7F, 0x02, 0x0C, 0x02, 0x7F}, {0x7F, 0x04, 0x08, 0x10, 0x7F},   // M N
  {0x3E, 0x41, 0x41, 0x41, 0x3E}, {0x7F, 0x09, 0x09, 0x09, 0x06},   // O P
  {0x3E, 0x41, 0x51, 0x21, 0x5E}, {0x7F, 0x09, 0x19, 0x29, 0x46},   // Q R
  {0x46, 0x49, 0x49, 0x49, 0x31}, {0x01, 0x01, 0x7F, 0x01, 0x01},   // S T
  {0x3F, 0x40, 0x40, 0x40, 0x3F}, {0x1F, 0x20, 0x40, 0x20, 0x1F},   // U V
  {0x3F, 0x40, 0x38, 0x40, 0x3F}, {0x63, 0x14, 0x08, 0x14, 0x63},   // W X
  {0x07, 0x08, 0x70, 0x08, 0x07}, {0x61, 0x51, 0x49, 0x45, 0x43},   // Y Z
};

static const uint8_t DOT[5]     = {0x00, 0x60, 0x60, 0x00, 0x00};
static const uint8_t SMALL_S[5] = {0x48, 0x54, 0x54, 0x54, 0x20};
static const uint8_t SMALL_X[5] = {0x44, 0x28, 0x10, 0x28, 0x44};

// Other characters are drawn as a space
static bool font_pixel(char c, int x, int y) {
  if (x >= 5 || y >= 7) return false;
  if (c >= '0' && c <= '9') return DIGITS[c - '0'][x] & (1 << y);
  if (c >= 'A' && c <= 'Z') return LETTERS[c - 'A'][x] & (1 << y);
  if (c == '.') return DOT[x] & (1 << y);
  if (c == 's') return SMALL_S[x] & (1 << y);
  if (c == 'x') return SMALL_X[x] & (1 << y);
  return false;
}

static void draw_text(chip_state_t *chip, int top, const char *text, uint32_t color) {
  uint8_t row[MAX_WIDTH * 4];
  int width = chip->width;
  int length = strlen(text);

  for (int y = 0; y < LINE_HEIGHT && top + y < (int)chip->height; y++) {
    for (int x = 0; x < width; x++) {
      int column = x - 2;   // small left margin
      int i = column / CHAR_WIDTH;
      bool on = column >= 0 && i < length && font_pixel(text[i], column % CHAR_WIDTH, y);
      uint32_t c = on ? color : 0x101418;
      row[x * 4 + 0] = c >> 16;
      row[x * 4 + 1] = c >> 8;
      row[x * 4 + 2] = c;
      row[x * 4 + 3] = 255;
    }
    buffer_write(chip->screen, (top + y) * width * 4, row, width * 4);
  }
}

// Top line: time since the latest message, or a warning when the bus is silent
static void draw_title(chip_state_t *chip) {
  char text[LINE_CHARS];
  uint64_t age = get_sim_nanos() - chip->last_message;
  unsigned tenths = age / 100000000;
  bool silent = age >= SILENCE_NS;
  if (silent) {
    snprintf(text, sizeof(text), "CAN MONITOR   NO MESSAGES %us", tenths / 10);
  } else {
    snprintf(text, sizeof(text), "CAN MONITOR   LAST %u.%us", tenths / 10, tenths % 10);
  }
  draw_text(chip, 2, text, silent ? RED : WHITE);
}

static void draw_lines(chip_state_t *chip) {
  char text[LINE_CHARS];
  const unsigned *totals = chip->totals;
  snprintf(text, sizeof(text), "OK %u   NAK %u   CRC %u", totals[OK], totals[NAK], totals[CRC]);
  draw_text(chip, 12, text, totals[NAK] || totals[CRC] ? RED : WHITE);

  for (int i = 0; i < LINES; i++) {
    const line_t *line = &chip->lines[i];
    if (line->repeats > 1) {
      unsigned shown = line->repeats > 9999 ? 9999 : line->repeats;
      snprintf(text, sizeof(text), "%s x%u", line->text, shown);
    } else {
      snprintf(text, sizeof(text), "%s", line->text);
    }
    draw_text(chip, FIRST_LINE + i * LINE_HEIGHT, text, line->result == OK ? GREEN : RED);
  }
}

static void on_screen_timer(void *user_data) {
  chip_state_t *chip = user_data;
  draw_title(chip);
  if (chip->lines_changed) {
    chip->lines_changed = false;
    draw_lines(chip);
  }
  timer_start_ns(chip->screen_timer, REFRESH_NS, false);
}

// ---------- Messages ----------

static int data_length(const uint8_t *frame) {
  int length = frame[4] & 0x0F;
  return length > 8 ? 8 : length;
}

static uint16_t crc16(const uint8_t *data, int length) {
  uint16_t crc = 0xFFFF;
  for (int i = 0; i < length; i++) {
    crc ^= data[i] << 8;
    for (int b = 0; b < 8; b++) {
      crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1;
    }
  }
  return crc;
}

static unsigned message_id(const uint8_t *frame) {
  unsigned id = (frame[0] << 3) | (frame[1] >> 5);
  if (frame[1] & 0x08) {   // extended 29-bit ID
    id = (id << 18) | ((frame[1] & 0x03) << 16) | (frame[2] << 8) | frame[3];
  }
  return id;
}

// Finds the line of an unanswered message that is now sent again
static line_t *find_retry(chip_state_t *chip, const line_t *message) {
  if (message->result != NAK) {
    return NULL;
  }
  for (int i = 0; i < LINES; i++) {
    line_t *line = &chip->lines[i];
    if (line->repeats && line->id == message->id) {
      // Only the newest line of this ID counts, so a later fault gets a new line
      return strcmp(line->text, message->text) == 0 ? line : NULL;
    }
  }
  return NULL;
}

static void show_message(chip_state_t *chip, bool ack) {
  const uint8_t *frame = chip->frame;
  int length = data_length(frame);
  uint16_t crc = (frame[5 + length] << 8) | frame[6 + length];
  bool crc_ok = crc == crc16(frame, 5 + length);

  char data[17] = "";
  if (frame[4] & 0x40) {
    strcpy(data, "REMOTE");   // remote request: asks for data, carries none
  } else {
    for (int i = 0; i < length; i++) {
      snprintf(&data[i * 2], 3, "%02X", frame[5 + i]);
    }
  }

  line_t message = { .id = message_id(frame), .repeats = 1 };
  message.result = !crc_ok ? CRC : ack ? OK : NAK;
  snprintf(message.text, LINE_CHARS, "%8X %d %-16s %s", message.id, length, data,
           RESULT_NAMES[message.result]);
  printf("%s\n", message.text);

  line_t *retry = find_retry(chip, &message);
  if (retry) {
    retry->repeats++;
  } else {
    memmove(&chip->lines[1], &chip->lines[0], sizeof(line_t) * (LINES - 1));
    chip->lines[0] = message;
  }
  chip->totals[message.result]++;
  chip->last_message = get_sim_nanos();
  chip->lines_changed = true;
}

// ---------- CAN bus ----------

// Runs the timer again after the given time, without building up delay
static void run_after(chip_state_t *chip, uint64_t nanos) {
  uint64_t now = get_sim_nanos();
  chip->next_time += nanos;
  timer_start_ns(chip->timer, chip->next_time > now ? chip->next_time - now : 1, false);
}

// Runs in the middle of every bit, and once more to check for the ACK
static void on_timer(void *user_data) {
  chip_state_t *chip = user_data;
  bool level = pin_read(chip->canl);

  if (chip->bit == chip->total_bits) {
    chip->receiving = false;
    show_message(chip, level == LOW);        // a receiver pulls the bus low = ACK
    return;
  }

  if (level) {
    chip->frame[chip->bit / 8] |= 0x80 >> (chip->bit % 8);
  }
  chip->bit++;
  if (chip->bit == 40) {                     // header complete: length is known
    chip->total_bits = (5 + data_length(chip->frame) + 2) * 8;
  }
  // The ACK starts in the middle of a bit, so look for it half a bit later
  run_after(chip, chip->bit == chip->total_bits ? BIT_NS * 3 / 2 : BIT_NS);
}

// CANL going low while the bus is quiet is the start bit of a message
static void on_bus_change(void *user_data, pin_t pin, uint32_t value) {
  chip_state_t *chip = user_data;
  if (chip->receiving || value != LOW) {
    return;
  }
  memset(chip->frame, 0, sizeof(chip->frame));
  chip->receiving = true;
  chip->bit = 0;
  chip->total_bits = 56;                     // shortest message, until the length is known
  chip->next_time = get_sim_nanos();
  run_after(chip, BIT_NS * 3 / 2);           // skip the start bit
}

// ---------- Setup ----------

void chip_init(void) {
  chip_state_t *chip = calloc(1, sizeof(chip_state_t));

  pin_init("GND", INPUT);
  pin_init("CANH", INPUT_PULLDOWN);          // always the opposite of CANL, so not read
  chip->canl = pin_init("CANL", INPUT_PULLUP);

  chip->screen = framebuffer_init(&chip->width, &chip->height);
  if (chip->width > MAX_WIDTH) {
    chip->width = MAX_WIDTH;
  }

  const timer_config_t timer_config = {
    .user_data = chip,
    .callback = on_timer,
  };
  chip->timer = timer_init(&timer_config);

  const pin_watch_config_t bus_watch = {
    .user_data = chip,
    .edge = FALLING,
    .pin_change = on_bus_change,
  };
  pin_watch(chip->canl, &bus_watch);

  const timer_config_t screen_timer_config = {
    .user_data = chip,
    .callback = on_screen_timer,
  };
  chip->screen_timer = timer_init(&screen_timer_config);

  draw_text(chip, 0, "", WHITE);             // background around the title and totals
  draw_text(chip, FIRST_LINE - LINE_HEIGHT, "", WHITE);
  chip->lines_changed = true;
  on_screen_timer(chip);                     // draws the screen and keeps it updated
}

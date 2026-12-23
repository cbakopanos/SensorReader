// Simple MCP2515 CAN controller for Wokwi.
// Works with the "autowp-mcp2515" Arduino library.
//
// Simplified: fixed 125 kbps, no message filters, no arbitration, and the
// bits on CANH/CANL are not laid out exactly like a real CAN frame.

#include "wokwi-api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Registers
#define CANSTAT  0x0E
#define CANCTRL  0x0F
#define CANINTE  0x2B
#define CANINTF  0x2C
#define EFLG     0x2D
#define TXB0CTRL 0x30   // the 3 send buffers are 0x10 apart
#define RXB0CTRL 0x60   // the 2 receive buffers are 0x10 apart

// Register bits
#define TXREQ 0x08      // message waiting to be sent
#define TXERR 0x10      // last send attempt failed
#define BUKT  0x04      // use receive buffer 1 when buffer 0 is full

// Operating modes (top 3 bits of CANCTRL)
#define MODE_NORMAL   0x00
#define MODE_LOOPBACK 0x40
#define MODE_LISTEN   0x60
#define MODE_CONFIG   0x80

#define BIT_NS   8000       // one bit at 125 kbps
#define RETRY_NS 10000000   // wait 10 ms after a failed send

typedef enum { IDLE, SENDING, RECEIVING, WAITING } bus_state_t;

typedef struct {
  pin_t cs, so, irq, canh, canl;
  spi_dev_t spi;
  timer_t timer;
  uint8_t regs[128];

  // Controls to simulate faults (click the chip while the simulation runs)
  uint32_t stop_sending;
  uint32_t stop_receiving;

  // Current SPI command
  uint8_t spi_byte;
  uint8_t command;
  uint8_t address;
  uint8_t mask;
  uint32_t count;

  // CAN bus
  bus_state_t state;
  uint8_t frame[15];        // 5 header bytes + up to 8 data bytes + 2 CRC bytes
  int bit;
  int total_bits;
  int tx_buffer;
  bool ack;
  uint64_t next_time;
} chip_state_t;

static void try_send(chip_state_t *chip);

// ---------- Helpers ----------

static uint8_t get_mode(chip_state_t *chip) {
  return chip->regs[CANCTRL] & 0xE0;
}

// INT goes LOW while an enabled interrupt flag is set
static void update_int(chip_state_t *chip) {
  bool active = chip->regs[CANINTF] & chip->regs[CANINTE];
  pin_write(chip->irq, active ? LOW : HIGH);
}

static void reset_chip(chip_state_t *chip) {
  memset(chip->regs, 0, sizeof(chip->regs));
  chip->regs[CANCTRL] = 0x87;
  chip->regs[CANSTAT] = MODE_CONFIG;
  update_int(chip);
}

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

// ---------- CAN bus ----------

// Dominant (0): CANH high, CANL low. Recessive (1): both lines released.
static void bus_dominant(chip_state_t *chip) {
  pin_mode(chip->canh, OUTPUT_HIGH);
  pin_mode(chip->canl, OUTPUT_LOW);
}

static void bus_release(chip_state_t *chip) {
  pin_mode(chip->canh, INPUT_PULLDOWN);
  pin_mode(chip->canl, INPUT_PULLUP);
}

// Runs the timer again after the given time, without building up delay
static void run_after(chip_state_t *chip, uint64_t nanos) {
  uint64_t now = get_sim_nanos();
  chip->next_time += nanos;
  timer_start_ns(chip->timer, chip->next_time > now ? chip->next_time - now : 1, false);
}

// Puts a received message into a free receive buffer
static void store_message(chip_state_t *chip, const uint8_t *frame) {
  int buffer;
  if (!(chip->regs[CANINTF] & 0x01)) {
    buffer = 0;
  } else if ((chip->regs[RXB0CTRL] & BUKT) && !(chip->regs[CANINTF] & 0x02)) {
    buffer = 1;
  } else {
    chip->regs[EFLG] |= (chip->regs[RXB0CTRL] & BUKT) ? 0x80 : 0x40;
    chip->regs[CANINTF] |= 0x20;
    printf("Receive buffers full, message lost\n");
    update_int(chip);
    return;
  }

  uint8_t *rx = &chip->regs[RXB0CTRL + buffer * 0x10];
  rx[0] &= ~0x08;
  if (frame[4] & 0x40) {
    rx[0] |= 0x08;         // remote request
  }
  memcpy(&rx[1], frame, 5 + data_length(frame));
  chip->regs[CANINTF] |= 1 << buffer;
  printf("Received ID 0x%X\n", message_id(frame));
  update_int(chip);
}

static void send_finished(chip_state_t *chip, bool ok) {
  uint8_t *ctrl = &chip->regs[TXB0CTRL + chip->tx_buffer * 0x10];
  if (ok) {
    *ctrl &= ~(TXREQ | TXERR);
    chip->regs[CANINTF] |= 0x04 << chip->tx_buffer;
    printf("Sent ID 0x%X\n", message_id(chip->frame));
  } else {
    *ctrl |= TXERR;        // TXREQ stays set, so it tries again
    chip->regs[CANINTF] |= 0x80;
    printf("No answer on the CAN bus for ID 0x%X, trying again\n", message_id(chip->frame));
  }
  update_int(chip);
}

// Starts sending the first waiting message, if the bus is free
static void try_send(chip_state_t *chip) {
  uint8_t mode = get_mode(chip);
  if (chip->state != IDLE || (mode != MODE_NORMAL && mode != MODE_LOOPBACK)) {
    return;
  }
  if (attr_read(chip->stop_sending)) {
    return;                // messages stay waiting until sending is allowed again
  }

  for (int i = 0; i < 3; i++) {
    uint8_t *tx = &chip->regs[TXB0CTRL + i * 0x10];
    if (!(tx[0] & TXREQ)) {
      continue;
    }
    chip->tx_buffer = i;
    int length = 5 + data_length(&tx[1]);
    memcpy(chip->frame, &tx[1], length);

    if (mode == MODE_LOOPBACK) {
      store_message(chip, chip->frame);
      send_finished(chip, true);
      continue;
    }
    if (pin_read(chip->canl) == LOW) {
      return;              // another chip is sending
    }

    uint16_t crc = crc16(chip->frame, length);
    chip->frame[length] = crc >> 8;
    chip->frame[length + 1] = crc & 0xFF;
    chip->total_bits = (length + 2) * 8;
    chip->bit = 0;
    chip->state = SENDING;
    chip->next_time = get_sim_nanos();
    bus_dominant(chip);    // start bit
    run_after(chip, BIT_NS);
    return;
  }
}

static void send_next_bit(chip_state_t *chip) {
  if (chip->bit < chip->total_bits) {
    bool one = chip->frame[chip->bit / 8] & (0x80 >> (chip->bit % 8));
    if (one) {
      bus_release(chip);
    } else {
      bus_dominant(chip);
    }
    chip->bit++;
    run_after(chip, BIT_NS);
  } else if (chip->bit == chip->total_bits) {
    bus_release(chip);     // give the receiver time to answer
    chip->bit++;
    run_after(chip, BIT_NS);
  } else {
    bool ok = pin_read(chip->canl) == LOW;   // receiver pulls the bus low = ACK
    send_finished(chip, ok);
    chip->state = WAITING;
    run_after(chip, ok ? 3 * BIT_NS : RETRY_NS);
  }
}

static void receive_next_bit(chip_state_t *chip) {
  if (chip->bit < 0) {                       // middle of the start bit
    chip->bit = 0;
  } else if (chip->bit < chip->total_bits) {
    if (pin_read(chip->canl)) {
      chip->frame[chip->bit / 8] |= 0x80 >> (chip->bit % 8);
    }
    chip->bit++;
    if (chip->bit == 40) {                   // header complete: length is known
      chip->total_bits = (5 + data_length(chip->frame) + 2) * 8;
    }
  } else if (chip->bit == chip->total_bits) {
    int length = chip->total_bits / 8 - 2;
    uint16_t crc = (chip->frame[length] << 8) | chip->frame[length + 1];
    chip->ack = crc == crc16(chip->frame, length);
    if (attr_read(chip->stop_receiving)) {
      chip->ack = false;                     // treat it as damaged: no answer, not stored
    }
    if (chip->ack && get_mode(chip) == MODE_NORMAL) {
      bus_dominant(chip);                    // ACK: tell the sender it arrived
    }
    chip->bit++;
  } else {
    bus_release(chip);
    if (chip->ack) {
      store_message(chip, chip->frame);
    } else {
      chip->regs[CANINTF] |= 0x80;           // report a message error, like the real chip
      update_int(chip);
    }
    chip->state = WAITING;
    run_after(chip, 3 * BIT_NS);
    return;
  }
  run_after(chip, BIT_NS);
}

static void on_timer(void *user_data) {
  chip_state_t *chip = user_data;
  if (chip->state == SENDING) {
    send_next_bit(chip);
  } else if (chip->state == RECEIVING) {
    receive_next_bit(chip);
  } else {
    chip->state = IDLE;
    try_send(chip);
  }
}

// CANL going low while the bus is quiet means another chip started a message
static void on_bus_change(void *user_data, pin_t pin, uint32_t value) {
  chip_state_t *chip = user_data;
  uint8_t mode = get_mode(chip);
  bool listening = mode == MODE_NORMAL || mode == MODE_LISTEN;
  bool free_now = chip->state == IDLE || chip->state == WAITING;
  if (value != LOW || !listening || !free_now) {
    return;
  }
  memset(chip->frame, 0, sizeof(chip->frame));
  chip->bit = -1;
  chip->total_bits = 40;
  chip->state = RECEIVING;
  chip->next_time = get_sim_nanos();
  run_after(chip, BIT_NS / 2);
}

// ---------- SPI ----------

static uint8_t read_reg(chip_state_t *chip, uint8_t address) {
  address &= 0x7F;
  if ((address & 0x0F) == 0x0E) address = CANSTAT;
  if ((address & 0x0F) == 0x0F) address = CANCTRL;
  return chip->regs[address];
}

static void write_reg(chip_state_t *chip, uint8_t address, uint8_t value) {
  address &= 0x7F;
  if ((address & 0x0F) == 0x0E) {
    return;                                  // CANSTAT is read-only
  }
  if ((address & 0x0F) == 0x0F) {
    chip->regs[CANCTRL] = value;
    chip->regs[CANSTAT] = value & 0xE0;      // the mode changes at once
    return;
  }
  bool tx_ctrl = address == 0x30 || address == 0x40 || address == 0x50;
  if (tx_ctrl && (value & TXREQ) && !(chip->regs[address] & TXREQ)) {
    value &= ~TXERR;                         // new message: clear the old error
  }
  chip->regs[address] = value;
  update_int(chip);
}

static uint8_t read_status(chip_state_t *chip) {
  uint8_t status = chip->regs[CANINTF] & 0x03;
  for (int i = 0; i < 3; i++) {
    if (chip->regs[TXB0CTRL + i * 0x10] & TXREQ) status |= 0x04 << (i * 2);
    if (chip->regs[CANINTF] & (0x04 << i)) status |= 0x08 << (i * 2);
  }
  return status;
}

// Handles one byte from the Arduino and returns the next byte to send back
static uint8_t handle_byte(chip_state_t *chip, uint8_t data) {
  uint32_t n = chip->count++;

  if (n == 0) {
    chip->command = data;
    if (data == 0xC0) {                      // RESET
      reset_chip(chip);
    } else if (data == 0xA0) {               // READ STATUS
      return read_status(chip);
    } else if ((data & 0xF8) == 0x80) {      // REQUEST TO SEND
      for (int i = 0; i < 3; i++) {
        uint8_t ctrl = TXB0CTRL + i * 0x10;
        if (data & (1 << i)) write_reg(chip, ctrl, chip->regs[ctrl] | TXREQ);
      }
    }
    return 0;
  }

  switch (chip->command) {
    case 0x03:                               // READ
      chip->address = (n == 1) ? data : chip->address + 1;
      return read_reg(chip, chip->address);

    case 0x02:                               // WRITE
      if (n == 1) {
        chip->address = data;
      } else {
        write_reg(chip, chip->address++, data);
      }
      return 0;

    case 0x05:                               // BIT MODIFY
      if (n == 1) {
        chip->address = data;
      } else if (n == 2) {
        chip->mask = data;
      } else if (n == 3) {
        uint8_t old = read_reg(chip, chip->address);
        write_reg(chip, chip->address, (old & ~chip->mask) | (data & chip->mask));
      }
      return 0;

    case 0xA0:                               // READ STATUS
      return read_status(chip);
  }
  return 0;
}

static void on_spi_done(void *user_data, uint8_t *buffer, uint32_t count) {
  chip_state_t *chip = user_data;
  if (count == 0) {
    return;
  }
  uint8_t reply = handle_byte(chip, buffer[0]);
  if (pin_read(chip->cs) == LOW) {
    chip->spi_byte = reply;
    spi_start(chip->spi, &chip->spi_byte, 1);
  }
}

static void on_cs_change(void *user_data, pin_t pin, uint32_t value) {
  chip_state_t *chip = user_data;
  if (value == LOW) {
    chip->count = 0;
    chip->spi_byte = 0;
    pin_mode(chip->so, OUTPUT);
    spi_start(chip->spi, &chip->spi_byte, 1);
  } else {
    spi_stop(chip->spi);
    pin_mode(chip->so, INPUT);               // let the other chip use SO
    try_send(chip);
  }
}

// ---------- Setup ----------

void chip_init(void) {
  chip_state_t *chip = calloc(1, sizeof(chip_state_t));

  chip->stop_sending = attr_init("stopSending", 0);
  chip->stop_receiving = attr_init("stopReceiving", 0);

  pin_init("VCC", INPUT);
  pin_init("GND", INPUT);
  chip->cs = pin_init("CS", INPUT_PULLUP);
  chip->so = pin_init("SO", INPUT);
  chip->irq = pin_init("INT", OUTPUT_HIGH);
  chip->canh = pin_init("CANH", INPUT_PULLDOWN);
  chip->canl = pin_init("CANL", INPUT_PULLUP);

  const spi_config_t spi_config = {
    .user_data = chip,
    .sck = pin_init("SCK", INPUT),
    .mosi = pin_init("SI", INPUT),
    .miso = chip->so,
    .mode = 0,
    .done = on_spi_done,
  };
  chip->spi = spi_init(&spi_config);

  const timer_config_t timer_config = {
    .user_data = chip,
    .callback = on_timer,
  };
  chip->timer = timer_init(&timer_config);

  const pin_watch_config_t cs_watch = {
    .user_data = chip,
    .edge = BOTH,
    .pin_change = on_cs_change,
  };
  pin_watch(chip->cs, &cs_watch);

  const pin_watch_config_t bus_watch = {
    .user_data = chip,
    .edge = FALLING,
    .pin_change = on_bus_change,
  };
  pin_watch(chip->canl, &bus_watch);

  reset_chip(chip);
}

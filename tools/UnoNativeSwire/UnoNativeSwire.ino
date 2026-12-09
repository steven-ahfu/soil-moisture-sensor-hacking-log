// ATmega328P Uno, 16 MHz. A0 is open drain with an external 3.3 V pull-up.
// UART is used only for host commands. The Uno generates and samples SWire locally.
#include <util/delay_basic.h>

#if !defined(__AVR_ATmega328P__) || F_CPU != 16000000UL
#error "Use a 16 MHz ATmega328P Uno."
#endif

static const uint8_t wireBit = _BV(PC0);
static const uint8_t divider = 72;
static uint8_t samples[768];
static uint8_t block[256];
static uint16_t captureLength = sizeof(samples);
static uint8_t unit = 10;
static bool halted;

static void sendBit(bool value) {
  const uint8_t low = value ? 4 * unit : unit;
  const uint8_t high = value ? unit : 4 * unit;
  DDRC |= wireBit;
  _delay_loop_1(low);
  DDRC &= ~wireBit;
  _delay_loop_1(high);
}

static void sendWord(uint8_t value, bool command = false) {
  sendBit(command);
  for (uint8_t mask = 0x80; mask; mask >>= 1) sendBit(value & mask);
  sendBit(false);
}

static void addressRegister(uint32_t address, bool read) {
  sendWord(0x5a, true);
  sendWord(address >> 16);
  sendWord(address >> 8);
  sendWord(address);
  sendWord(read ? 0x80 : 0);
}

static void writeBytes(uint16_t address, const uint8_t *values, uint8_t count) {
  const uint8_t saved = SREG;
  cli();
  addressRegister(address, false);
  for (uint8_t i = 0; i < count; ++i) sendWord(values[i]);
  sendWord(0xff, true);
  SREG = saved;
}

static void writeReg(uint16_t address, uint8_t value) {
  writeBytes(address, &value, 1);
}

static bool readByte(uint8_t &value, uint16_t &period) {
  uint8_t *cursor = samples;
  uint16_t count = captureLength;
  uint8_t sample;
  const uint8_t saved = SREG;
  cli();
  DDRC |= wireBit;
  _delay_loop_1(unit);
  asm volatile(
      "cbi %[ddr], 0\n\t"
      "1: in %[sample], %[pin]\n\t"
      "st X+, %[sample]\n\t"
      "sbiw %[count], 1\n\t"
      "brne 1b"
      : [cursor] "+x"(cursor), [count] "+w"(count), [sample] "=&r"(sample)
      : [ddr] "I"(_SFR_IO_ADDR(DDRC)), [pin] "I"(_SFR_IO_ADDR(PINC))
      : "memory", "cc");
  SREG = saved;

  // Each reply has eight data pulses and a short terminator. Ignore the
  // master's strobe and derive duty-cycle thresholds from the actual reply.
  uint16_t starts[9], widths[9], index = 0;
  while (index < captureLength && !(samples[index] & wireBit)) ++index;
  for (uint8_t bit = 0; bit < 9; ++bit) {
    while (index < captureLength && (samples[index] & wireBit)) ++index;
    starts[bit] = index;
    while (index < captureLength && !(samples[index] & wireBit)) ++index;
    if (index == captureLength) return false;
    widths[bit] = index - starts[bit];
  }
  while (index < captureLength && (samples[index] & wireBit)) ++index;
  if (index != captureLength) return false;
  period = (starts[8] - starts[0] + 4) / 8;
  if (period < 6 || period > 90) return false;
  value = 0;
  for (uint8_t bit = 0; bit < 9; ++bit) {
    if (bit < 8) {
      const uint16_t interval = starts[bit+1] - starts[bit];
      if (interval * 4 < period * 3 || interval * 4 > period * 5) return false;
    }
    const bool longPulse = widths[bit] * 5 >= period * 3;
    if (!longPulse && widths[bit] * 5 > period * 2) return false;
    if (bit < 8) value = (value << 1) | longPulse;
    else if (longPulse) return false;
  }
  return true;
}

static void beginRead(uint32_t address) {
  const uint8_t saved = SREG;
  cli();
  addressRegister(address, true);
  SREG = saved;
}

static void endRead() {
  const uint8_t saved = SREG;
  cli();
  sendWord(0xff, true);
  SREG = saved;
}

static bool readReg(uint16_t address, uint8_t &value, uint16_t &period) {
  beginRead(address);
  const bool ok = readByte(value, period);
  endRead();
  return ok;
}

// Live, read-only data fields from the AY303Z_46 ELF. The sampling command
// leaves the application running. The stock and custom memory maps differ.
static bool readField(uint32_t address, uint8_t length, uint32_t &value) {
  uint16_t period;
  value = 0;
  beginRead(address);
  bool ok = true;
  for (uint8_t i = 0; i < length && ok; ++i) {
    uint8_t byteValue;
    ok = readByte(byteValue, period);
    if (ok) value |= uint32_t(byteValue) << (8 * i);
  }
  endRead();
  return ok;
}

static void pilotStatus() {
  uint8_t value;
  uint16_t period;
  uint32_t pc, coefficient, seconds, counts, mv, networkFlags, commissioning, init;
  captureLength = sizeof(samples);
  writeReg(0xb2, divider);
  if (!readReg(0xb2, value, period) || value != divider ||
      !readField(0x06bc, 4, pc)) {
    Serial.println(F("WAIT"));
    return;
  }
  if (!readField(0x429f0, 4, coefficient) || !readField(0x42954, 4, seconds) ||
      !readField(0x429f8, 4, counts) || !readField(0x429b8, 2, mv) ||
      !readField(0x455ad, 1, networkFlags) ||
      !readField(0x42557, 4, commissioning) || !readField(0x4255b, 2, init)) {
    Serial.println(F("WAIT"));
    return;
  }
  Serial.print(F("PILOT ")); Serial.print(pc, HEX);
  Serial.print(' '); Serial.print(coefficient);
  Serial.print(' '); Serial.print(seconds);
  Serial.print(' '); Serial.print(uint16_t(counts));
  Serial.print(' '); Serial.print(counts >> 16);
  Serial.print(' '); Serial.print(mv);
  // Bit read by zb_isDeviceJoinedNwk() in this build.
  Serial.print(' '); Serial.print((networkFlags >> 2) & 1);
  Serial.print(' '); Serial.print(commissioning, HEX);
  Serial.print(' '); Serial.println(init, HEX);
}

static bool acquire() {
  captureLength = sizeof(samples);
  uint8_t value;
  uint16_t period;
  for (uint8_t attempt = 0; attempt < 16; ++attempt) {
    writeReg(0x0602, 5);
  }
  writeReg(0xb2, divider);
  if (!readReg(0xb2, value, period) || value != divider) return false;
  if (!readReg(0x0602, value, period) || value != 5) return false;
  const uint16_t needed = 11 * period + 32;
  if (needed < sizeof(samples)) captureLength = needed;
  halted = true;
  return true;
}

static bool flashRead(uint32_t address, uint16_t length) {
  uint8_t state;
  uint16_t period;
  if (!halted || !readReg(0x0602, state, period) || state != 5) return false;
  const uint8_t spiRead[] = {0x03, uint8_t(address >> 16), uint8_t(address >> 8), uint8_t(address), 0};
  writeReg(0xb3, 0x80); // FIFO addressing for the SPI data register.
  writeReg(0x0d, 0);
  writeBytes(0x0c, spiRead, sizeof(spiRead));
  writeReg(0x0d, 0x0a); // Enable SPI auto-read.
  beginRead(0x0c);
  uint16_t i = 0;
  while (i < length && readByte(block[i], period)) ++i;
  endRead();
  writeReg(0x0d, 1);    // Release flash chip select.
  writeReg(0xb3, 0);    // Restore normal register addressing.
  return i == length;
}

static uint16_t crc16(uint16_t crc, const uint8_t *data, uint16_t length) {
  for (uint16_t i = 0; i < length; ++i) {
    crc ^= uint16_t(data[i]) << 8;
    for (uint8_t bit = 0; bit < 8; ++bit)
      crc = crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1;
  }
  return crc;
}

static bool flashStatus(uint8_t &status) {
  uint16_t period;
  writeReg(0x0d, 0);
  writeReg(0x0c, 0x05);
  writeReg(0x0c, 0); // Clock in the status byte.
  const bool ok = readReg(0x0c, status, period);
  writeReg(0x0d, 1);
  return ok && status != 0xff;
}

static bool changeAppPage(uint8_t cmd) {
  // Only the factory application footprint on this 512 KiB AY-303Z.
  // E erases one aligned 4 KiB sector. P programs one aligned 256 B page.
  uint8_t address[3], trailer[2], status;
  uint16_t period;
  if (Serial.readBytes((char *)address, 3) != 3) return false;
  const uint32_t offset = (uint32_t(address[0]) << 16) | (uint16_t(address[1]) << 8) | address[2];
  uint16_t crc = crc16(0xffff, &cmd, 1);
  crc = crc16(crc, address, 3);
  if (cmd == 'P') {
    if (Serial.readBytes((char *)block, sizeof(block)) != sizeof(block)) return false;
    crc = crc16(crc, block, sizeof(block));
  }
  if (Serial.readBytes((char *)trailer, 2) != 2 ||
      crc != ((uint16_t(trailer[0]) << 8) | trailer[1]) ||
      offset >= 0x22000UL || (offset & (cmd == 'E' ? 4095 : 255)) ||
      !halted || !readReg(0x0602, status, period) || status != 5) return false;
  writeReg(0x0d, 0);
  writeReg(0x0c, 0x06);
  writeReg(0x0d, 1);
  if (!flashStatus(status) || (status & 3) != 2) return false;
  writeReg(0xb3, 0x80);
  writeReg(0x0d, 0);
  writeReg(0x0c, cmd == 'E' ? 0x20 : 0x02);
  writeBytes(0x0c, address, 3);
  if (cmd == 'P') {
    for (uint16_t i = 0; i < sizeof(block); i += 16) writeBytes(0x0c, block + i, 16);
  }
  writeReg(0x0d, 1);
  writeReg(0xb3, 0);
  for (uint8_t attempt = 0; attempt < 100; ++attempt) {
    if (!flashStatus(status)) return false;
    if (!(status & 1)) return !(status & 2);
    delay(3);
  }
  return false;
}

void setup() {
  DDRC &= ~wireBit;
  PORTC &= ~wireBit;
  Serial.begin(115200);
  Serial.setTimeout(250);
}

void loop() {
  if (!Serial.available()) return;
  const char cmd = Serial.read();
  if (cmd == 'I') {
    Serial.println(F("UNO-SWIRE-1"));
  } else if (cmd == 'V') {
    Serial.println(F("AY303Z-APP-WRITER-1"));
  } else if (cmd == 'D') {
    pilotStatus();
  } else if (cmd == 'L') {
    // Sample the open-drain programming line while the Uno is releasing it.
    Serial.print(F("LINE "));
    Serial.print(analogRead(A0));
    Serial.print(' '); Serial.println(digitalRead(A0));
  } else if (cmd == 'A') {
    // The separate A1 jumper can probe the battery terminal while A0 stays on SWire.
    analogRead(A1);
    Serial.print(F("A1 ")); Serial.println(analogRead(A1));
  } else if (cmd == 'G' && halted) {
    writeReg(0x0602, 0x08); // CPU Go, resume execution after a diagnostic halt.
    halted = false;
    Serial.println(F("GO"));
  } else if (cmd == 'E' || cmd == 'P') {
    Serial.println(changeAppPage(cmd) ? F("OK") : F("ERR"));
  } else if (cmd == 'H') {
    Serial.println(acquire() ? F("HOLD") : F("WAIT"));
  } else if (cmd == 'X') {
    writeReg(0x006f, 0x22);
    halted = false;
    Serial.println(F("RELEASE"));
  } else if (cmd == 'R') {
    uint8_t fields[5];
    if (Serial.readBytes((char *)fields, sizeof(fields)) != sizeof(fields)) {
      Serial.println(F("ERR"));
      return;
    }
    const uint32_t address = (uint32_t(fields[0]) << 16) | (uint16_t(fields[1]) << 8) | fields[2];
    const uint16_t length = (uint16_t(fields[3]) << 8) | fields[4];
    if (length == 0 || length > sizeof(block) || address + length > 0x80000UL || !flashRead(address, length)) {
      Serial.println(F("ERR"));
      return;
    }
    const uint16_t crc = crc16(0xffff, block, length);
    Serial.println(F("DATA"));
    Serial.write(fields, sizeof(fields));
    Serial.write(block, length);
    Serial.write(uint8_t(crc >> 8)); Serial.write(uint8_t(crc));
  }
}

// WattCycle BMS frames (see wattcycle_proto.h).
#include "wattcycle_proto.h"

#include <cstring>

namespace wattcycle {

uint16_t crc16(const uint8_t* d, size_t n) {
  // Modbus CRC16 (poly 0xA001 reflected, start 0xFFFF); the frame carries it high byte first.
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < n; i++) {
    crc ^= d[i];
    for (int b = 0; b < 8; b++) crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
  }
  return crc;
}

size_t buildRead(uint8_t head, uint16_t dp, uint8_t* o) {
  o[0] = head;
  o[1] = 0x00;  // old protocol: no info block (every WattCycle answers this)
  o[2] = 0x01;
  o[3] = 0x03;
  o[4] = dp >> 8;
  o[5] = dp & 0xFF;
  o[6] = 0;
  o[7] = 0;
  const uint16_t c = crc16(o, 8);
  o[8] = c >> 8;
  o[9] = c & 0xFF;
  o[10] = 0x0D;
  return 11;
}

static uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

size_t frameLength(const uint8_t* d, size_t n) {
  if (n < 8 || (d[0] != 0x7E && d[0] != 0x1E)) return 0;
  return (size_t)be16(d + 6) + 11;
}

bool parseFrame(const uint8_t* d, size_t n, uint16_t& dp, const uint8_t*& data, size_t& len) {
  if (n < 11 || frameLength(d, n) != n || d[n - 1] != 0x0D) return false;
  if (d[3] & 0x80) return false;  // error answer
  if (crc16(d, n - 3) != be16(d + n - 3)) return false;
  dp = be16(d + 4);
  data = d + 8;
  len = n - 11;
  return true;
}

static float temp(uint16_t v) { return (v - 2730) / 10.0f; }

/** Current: bit 7 sign, bit 6 "tenths", the rest the value. */
static float current(const uint8_t* p) {
  const float v = (float)(((p[0] & 0x3F) << 8) | p[1]);
  const float a = (p[0] & 0x40) ? v / 10 : v;
  return (p[0] & 0x80) ? -a : a;
}

bool parseAnalog(const uint8_t* d, size_t n, Reading& r) {
  r = Reading();
  size_t o = 0;
  auto need = [&](size_t k) { return o + k <= n; };
  if (!need(1)) return false;
  const int cells = d[o++];
  if (cells < 1 || cells > 32 || !need(cells * 2 + 1)) return false;
  for (int i = 0; i < cells; i++, o += 2)
    if (i < MAX_CELLS) r.cellV[i] = be16(d + o) / 1000.0f;
  r.cells = cells < MAX_CELLS ? cells : MAX_CELLS;
  const int temps = d[o++];
  if (temps > 16 || !need(temps * 2)) return false;
  for (int i = 0; i < temps; i++, o += 2) {
    const float c = temp(be16(d + o));
    if (i == 0) r.mosC = c;
    else if (i == 1) r.pcbC = c;
    else if (i - 2 < MAX_CELL_TEMPS) r.cellC[i - 2] = c, r.nCellTemps = i - 1;
  }
  if (!need(14)) return false;
  r.amps = current(d + o), o += 2;
  r.volts = be16(d + o) / 100.0f, o += 2;
  r.remainAh = be16(d + o) / 10.0f, o += 2;
  r.fullAh = be16(d + o) / 10.0f, o += 2;
  r.cycles = be16(d + o), o += 2;
  r.designAh = be16(d + o) / 10.0f, o += 2;
  r.soc = be16(d + o), o += 2;
  if (n - o >= 18) {  // newer BMS firmware
    r.soh = be16(d + o), o += 2;
    o += 4;  // charge put through, Ah x 10
    const int32_t mins = (int32_t)be32(d + o);
    o += 4;
    if (mins > 0 && mins < 100000) r.ttgMin = (float)mins;
  }
  return true;
}

bool parseWarnings(const uint8_t* d, size_t n, Warnings& w) {
  w = Warnings();
  size_t o = 0;
  if (n < 1) return false;
  const int cells = d[o++];
  if (cells > 32 || o + cells + 1 > n) return false;
  o += cells;  // per-cell state
  const int temps = d[o++];
  if (temps > 16 || o + temps + 14 > n) return false;
  o += temps;  // MOS, PCB and cell temperature states
  o += 3;      // charge current, voltage, discharge current states
  w.mode = d[o++];
  w.prot1 = d[o++];
  w.prot2 = d[o++];
  o++;         // status 3
  o++;         // reserved
  w.fault = d[o++];
  o += 2;      // reserved
  w.warn1 = d[o++];
  w.warn2 = d[o++];
  for (int i = 0; i < cells && i < 32; i++) {
    const size_t b = o + i / 8;
    if (b < n && (d[b] >> (i % 8) & 1)) w.balancing |= 1u << i;
  }
  w.have = true;
  return true;
}

static void text(char* out, const uint8_t* p) {
  int k = 0;
  for (int i = 0; i < 20; i++)
    if (p[i] >= 0x20 && p[i] < 0x7F) out[k++] = (char)p[i];
    else if (!p[i]) break;
  while (k && out[k - 1] == ' ') k--;
  out[k] = 0;
}

bool parseProduct(const uint8_t* d, size_t n, Product& p) {
  p = Product();
  if (n < 60) return false;
  text(p.firmware, d);
  text(p.maker, d + 20);
  text(p.serial, d + 40);
  return true;
}

}  // namespace wattcycle

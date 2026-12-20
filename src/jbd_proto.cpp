// JBD battery BMS frames (see jbd_proto.h).
#include "jbd_proto.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace jbd {

static uint16_t u16(const uint8_t* d) { return (uint16_t)(d[0] << 8 | d[1]); }

size_t buildRead(uint8_t cmd, uint8_t* out) {
  const uint16_t chk = (uint16_t)(0x10000 - cmd);
  const uint8_t f[7] = {0xDD, 0xA5, cmd, 0x00, (uint8_t)(chk >> 8), (uint8_t)chk, 0x77};
  memcpy(out, f, sizeof f);
  return sizeof f;
}

size_t frameLength(const uint8_t* d, size_t n) {
  if (n < 4 || d[0] != 0xDD) return 0;
  return (size_t)d[3] + 7;
}

bool parseFrame(const uint8_t* d, size_t n, uint8_t& cmd, const uint8_t*& data, size_t& len) {
  const size_t want = frameLength(d, n);
  if (!want || n < want || d[want - 1] != 0x77) return false;
  len = d[3];
  uint32_t sum = d[2] + d[3];
  for (size_t i = 0; i < len; i++) sum += d[4 + i];
  if ((uint16_t)(0x10000 - sum) != u16(d + 4 + len)) return false;
  if (d[2] != 0) return false;  // the BMS said no
  cmd = d[1];
  data = d + 4;
  return true;
}

bool parseBasic(const uint8_t* d, size_t n, wattcycle::Reading& r, wattcycle::Warnings& w) {
  if (n < 23) return false;
  r.volts = u16(d) / 100.0f;
  r.amps = (int16_t)u16(d + 2) / 100.0f;  // + charging
  r.remainAh = u16(d + 4) / 100.0f;
  r.fullAh = r.designAh = u16(d + 6) / 100.0f;
  r.cycles = u16(d + 8);
  r.soc = d[19];
  int cells = d[21];
  r.cells = cells > wattcycle::MAX_CELLS ? wattcycle::MAX_CELLS : cells;
  const int ntc = d[22];
  r.nCellTemps = 0;
  for (int i = 0; i < ntc && 23 + 2 * i + 1 < (int)n && r.nCellTemps < wattcycle::MAX_CELL_TEMPS; i++)
    r.cellC[r.nCellTemps++] = (u16(d + 23 + 2 * i) - 2731) / 10.0f;  // 0.1 K
  // protection bits, put where the WattCycle has them (bridge.cpp turns them into the GX's alarms)
  const uint16_t p = u16(d + 16);
  w = wattcycle::Warnings();
  w.have = true;
  w.prot1 = (uint8_t)((p & 0x0F)                 // cell over/under, pack over/under voltage
                      | (p >> 8 & 1) << 4        // charge over-current
                      | (p >> 9 & 1) << 5        // discharge over-current
                      | (p >> 10 & 1) << 6);     // short circuit
  w.prot2 = (uint8_t)((p >> 4 & 1)               // charge hot
                      | (p >> 6 & 1) << 1        // discharge hot
                      | (p >> 5 & 1) << 2        // charge cold
                      | (p >> 7 & 1) << 3);      // discharge cold
  w.fault = (uint8_t)(p >> 11 & 1);              // the BMS's measuring chip failed
  w.mode = d[20];                                // MOS state: bit 0 charging on, bit 1 discharging on
  w.balancing = u16(d + 12) | (uint32_t)u16(d + 14) << 16;
  return true;
}

bool parseCells(const uint8_t* d, size_t n, wattcycle::Reading& r) {
  if (n < 2) return false;
  const int cells = (int)(n / 2) > wattcycle::MAX_CELLS ? wattcycle::MAX_CELLS : (int)(n / 2);
  for (int i = 0; i < cells; i++) r.cellV[i] = u16(d + 2 * i) / 1000.0f;
  if (!r.cells) r.cells = cells;
  return true;
}

bool parseName(const uint8_t* d, size_t n, wattcycle::Product& p) {
  if (!n) return false;
  size_t k = 0;
  for (size_t i = 0; i < n && k < sizeof p.firmware - 1; i++)
    if (d[i] >= 0x20 && d[i] < 0x7F) p.firmware[k++] = (char)d[i];
  p.firmware[k] = 0;
  return k > 0;
}

}  // namespace jbd

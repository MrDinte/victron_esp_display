// See basen_proto.h.
#include "basen_proto.h"

#include <cmath>

namespace basen {

static constexpr uint8_t ADDRESS = 0x16;

static uint16_t sum(const uint8_t* d, size_t n) {
  uint16_t s = 0;
  for (size_t i = 0; i < n; i++) s = (uint16_t)(s + d[i]);
  return s;
}
static uint32_t u32(const uint8_t* d) { return d[0] | (uint32_t)d[1] << 8 | (uint32_t)d[2] << 16 | (uint32_t)d[3] << 24; }
static uint16_t u16(const uint8_t* d) { return (uint16_t)(d[0] | d[1] << 8); }

size_t buildRead(uint8_t type, uint8_t* out) {
  out[0] = 0x3A;
  out[1] = ADDRESS;
  out[2] = type;
  out[3] = 1;
  out[4] = 0;
  const uint16_t s = sum(out + 1, 4);
  out[5] = (uint8_t)s;
  out[6] = (uint8_t)(s >> 8);
  out[7] = 0x0D;
  out[8] = 0x0A;
  return 9;
}

size_t frameLength(const uint8_t* d, size_t n) {
  if (n < 4 || (d[0] != 0x3A && d[0] != 0x3B) || d[1] != ADDRESS) return 0;
  return (size_t)d[3] + 8;
}

bool parseFrame(const uint8_t* d, size_t n, uint8_t& type, const uint8_t*& data, size_t& len) {
  const size_t want = frameLength(d, n);
  if (!want || n != want || d[n - 2] != 0x0D || d[n - 1] != 0x0A) return false;
  const size_t l = d[3];
  if (sum(d + 1, l + 3) != u16(d + 4 + l)) return false;
  type = d[2];
  data = d + 4;
  len = l;
  return true;
}

bool parseStatus(const uint8_t* d, size_t n, wattcycle::Reading& r, wattcycle::Warnings& w) {
  if (n < 21) return false;
  r.amps = (int32_t)u32(d) * 0.001f;  // + charging
  r.volts = u32(d + 4) * 0.001f;
  r.nCellTemps = 0;
  for (int i = 0; i < 4 && r.nCellTemps < wattcycle::MAX_CELL_TEMPS; i++) r.cellC[r.nCellTemps++] = (int8_t)d[8 + i];
  r.remainAh = u32(d + 12) * 0.001f;
  r.soc = d[20];
  const uint8_t cs = d[16], ds = d[17], cw = d[18], dw = d[19];
  const uint32_t bal = w.balancing;
  w = wattcycle::Warnings();
  w.have = true;
  w.balancing = bal;
  // charging states: 0 over-current, 1 hot, 2 cold, 3 cell over-voltage, (4 full), 7 charge MOS on
  // discharging states: 0 over-current, 1 hot, 2 cold, 3 cell under-voltage, 4 empty, 5 short, 7 discharge MOS on
  w.prot1 = (uint8_t)((cs >> 3 & 1)              // cell over-voltage
                      | (ds >> 3 & 1) << 1       // cell under-voltage
                      | (ds >> 4 & 1) << 3       // empty
                      | (cs & 1) << 4            // charge over-current
                      | (ds & 1) << 5            // discharge over-current
                      | (ds >> 5 & 1) << 6);     // short circuit
  w.prot2 = (uint8_t)((cs >> 1 & 1)              // charge hot
                      | (ds >> 1 & 1) << 1       // discharge hot
                      | (cs >> 2 & 1) << 2       // charge cold
                      | (ds >> 2 & 1) << 3);     // discharge cold
  // warnings: 0 over-current, 1 hot, 2 cold (charging and discharging), discharging 6 cell under-voltage
  w.warn1 = (uint8_t)((dw >> 6 & 1) << 1 | (cw & 1) << 4 | (dw & 1) << 5);
  w.warn2 = (uint8_t)((cw >> 1 & 1) | (dw >> 1 & 1) << 1 | (cw >> 2 & 1) << 2 | (dw >> 2 & 1) << 3);
  w.mode = (uint8_t)((cs >> 7 & 1) | (ds >> 7 & 1) << 1);  // bit 0 charging on, bit 1 discharging on (as JBD)
  return true;
}

bool parseInfo(const uint8_t* d, size_t n, wattcycle::Reading& r) {
  if (n < 24) return false;
  const float design = u32(d) * 0.001f, real = u32(d + 8) * 0.001f;
  if (design > 0) r.designAh = design;
  r.fullAh = real > 0 ? real : r.designAh;
  r.cycles = u16(d + 22);
  return true;
}

int parseCells(uint8_t type, const uint8_t* d, size_t n, wattcycle::Reading& r) {
  if (type != T_CELLS1 && type != T_CELLS2) return 0;
  const int first = type == T_CELLS1 ? 0 : 12;
  int got = 0;
  for (size_t i = 0; i + 1 < n && i / 2 < 12; i += 2) {
    const int c = first + (int)(i / 2);
    const uint16_t mv = u16(d + i);
    if (!mv || c >= wattcycle::MAX_CELLS) continue;
    r.cellV[c] = mv * 0.001f;
    if (c + 1 > r.cells) r.cells = c + 1;
    got++;
  }
  return got;
}

bool parseBalancing(const uint8_t* d, size_t n, uint32_t& bits) {
  if (n < 9) return false;
  bits = u32(d + 4);  // bytes 4-7: cells 1-32, lowest bit first
  return true;
}

}  // namespace basen

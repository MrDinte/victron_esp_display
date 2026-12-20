// PC test of the JBD frame code (jbd_proto.cpp). The basic-info answer is the example in JBD's protocol
// document (also used by the Overkill Solar and esphome-jbd-bms docs). Run: sh tools/test_wattcycle.sh
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "../src/jbd_proto.h"
using namespace wattcycle;

static const uint8_t BASIC[] = {0xDD, 0x03, 0x00, 0x1B, 0x17, 0x00, 0x00, 0x00, 0x02, 0xD0, 0x03, 0xE8, 0x00, 0x00, 0x20, 0x78, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x48, 0x03, 0x0F, 0x02, 0x0B, 0x76, 0x0B, 0x82, 0xFB, 0xFF, 0x77};
static const uint8_t CELLS[] = {0xDD, 0x04, 0x00, 0x08, 0x0D, 0x02, 0x0D, 0x01, 0x0D, 0x03, 0x0C, 0xFF, 0xFE, 0xC0, 0x77};

static bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }

static void fixSum(uint8_t* f) {
  unsigned s = f[2] + f[3];
  for (int i = 0; i < f[3]; i++) s += f[4 + i];
  const uint16_t c = (uint16_t)(0x10000 - s);
  f[4 + f[3]] = (uint8_t)(c >> 8);
  f[5 + f[3]] = (uint8_t)c;
}

int main() {
  uint8_t req[7];
  assert(jbd::buildRead(jbd::CMD_BASIC, req) == 7);
  static const uint8_t WANT3[] = {0xDD, 0xA5, 0x03, 0x00, 0xFF, 0xFD, 0x77};
  static const uint8_t WANT4[] = {0xDD, 0xA5, 0x04, 0x00, 0xFF, 0xFC, 0x77};
  assert(!memcmp(req, WANT3, 7));
  jbd::buildRead(jbd::CMD_CELLS, req);
  assert(!memcmp(req, WANT4, 7));

  assert(jbd::frameLength(BASIC, 4) == sizeof BASIC);
  uint8_t cmd;
  const uint8_t* d;
  size_t n;
  assert(jbd::parseFrame(BASIC, sizeof BASIC, cmd, d, n) && cmd == jbd::CMD_BASIC && n == 27);
  assert(!jbd::parseFrame(BASIC, sizeof BASIC - 1, cmd, d, n));  // not all there yet
  Reading r;
  Warnings w;
  assert(jbd::parseBasic(d, n, r, w));
  assert(near(r.volts, 58.88f) && near(r.amps, 0) && near(r.remainAh, 7.2f) && near(r.fullAh, 10) && r.cycles == 0);
  assert(near(r.soc, 72) && r.cells == 15 && r.nCellTemps == 2 && near(r.cellC[0], 20.3f) && near(r.cellC[1], 21.5f));
  assert(w.have && !w.prot1 && !w.prot2 && !w.fault && w.mode == 3 && !w.balancing);
  assert(std::isnan(r.soh) && std::isnan(r.mosC));

  // discharging 12.34 A, cell 1 over-voltage, charge over-current, discharge cold, chip error, cells 2 and 17 balancing
  uint8_t f[sizeof BASIC];
  memcpy(f, BASIC, sizeof f);
  f[6] = 0xFB, f[7] = 0x2E;           // -1234 x 10 mA
  f[16] = 0x00, f[17] = 0x02;         // balance low: cell 2
  f[18] = 0x00, f[19] = 0x01;         // balance high: cell 17
  f[20] = 0x09, f[21] = 0x81;         // bits 0, 7, 8, 11
  fixSum(f);
  assert(jbd::parseFrame(f, sizeof f, cmd, d, n));
  assert(jbd::parseBasic(d, n, r, w));
  assert(near(r.amps, -12.34f));
  assert(w.prot1 == (1 | 1 << 4) && w.prot2 == 1 << 3 && w.fault == 1 && w.balancing == (2u | 1u << 16));
  f[10] ^= 1;
  assert(!jbd::parseFrame(f, sizeof f, cmd, d, n));  // checksum

  uint8_t no[sizeof BASIC];
  memcpy(no, BASIC, sizeof no);
  no[2] = 0x80;  // the BMS said no
  fixSum(no);
  assert(!jbd::parseFrame(no, sizeof no, cmd, d, n));

  assert(jbd::parseFrame(CELLS, sizeof CELLS, cmd, d, n) && cmd == jbd::CMD_CELLS && n == 8);
  Reading c;
  assert(jbd::parseCells(d, n, c) && c.cells == 4 && near(c.cellV[0], 3.330f) && near(c.cellV[3], 3.327f));

  static const uint8_t NAME[] = {0xDD, 0x05, 0x00, 0x08, 'S', 'P', '0', '4', 'S', '0', '3', '4', 0, 0, 0x77};
  uint8_t nm[sizeof NAME];
  memcpy(nm, NAME, sizeof nm);
  fixSum(nm);
  Product p;
  assert(jbd::parseFrame(nm, sizeof nm, cmd, d, n) && cmd == jbd::CMD_NAME && jbd::parseName(d, n, p) && !strcmp(p.firmware, "SP04S034"));

  printf("jbd frames: all good (BMS name %s)\n", p.firmware);
  return 0;
}

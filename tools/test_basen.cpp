// PC test of the Basen frame code (basen_proto.cpp). The answers are the sample frames in
// syssi/esphome-basen-bms (Apache-2.0, docs/pdus/responses.txt). Run: sh tools/test_wattcycle.sh
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "../src/basen_proto.h"
using namespace wattcycle;

static const uint8_t STATUS[] = {0x3a, 0x16, 0x2a, 0x18, 0x03, 0xe5, 0xff, 0xff, 0x06, 0x64, 0x00, 0x00, 0x12, 0x14, 0x19, 0x19,
                                 0x35, 0x3d, 0x00, 0x00, 0x80, 0x80, 0x00, 0x00, 0x0e, 0x02, 0x00, 0x00, 0x82, 0x05, 0x0d, 0x0a};
static const uint8_t INFO[] = {0x3a, 0x16, 0x2b, 0x18, 0xa0, 0x86, 0x01, 0x00, 0x00, 0x64, 0x00, 0x00, 0x91, 0xa0, 0x01, 0x00,
                               0x00, 0x00, 0x00, 0x00, 0x30, 0x75, 0x00, 0x00, 0x71, 0x53, 0x07, 0x00, 0x86, 0x04, 0x0d, 0x0a};
static const uint8_t CELLS[] = {0x3a, 0x16, 0x24, 0x18, 0x96, 0x0c, 0x97, 0x0c, 0x98, 0x0c, 0x96, 0x0c, 0x96, 0x0c, 0x98, 0x0c,
                                0x98, 0x0c, 0x97, 0x0c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x6a, 0x05, 0x0d, 0x0a};
static const uint8_t BAL[] = {0x3a, 0x16, 0xfe, 0x13, 0x00, 0xf9, 0x0f, 0x2c, 0x80, 0x80, 0x00, 0x00, 0x80, 0x00,
                              0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x76, 0x53, 0x61, 0x07, 0x05, 0x0d, 0x0a};

static bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }

int main() {
  uint8_t req[9];
  assert(basen::buildRead(basen::T_STATUS, req) == 9);
  // the request in the protocol notes, with start 3A: 3A 16 2A 01 00 41 00 0D 0A
  static const uint8_t WANT[] = {0x3A, 0x16, 0x2A, 0x01, 0x00, 0x41, 0x00, 0x0D, 0x0A};
  assert(!memcmp(req, WANT, 9));

  uint8_t t;
  const uint8_t* d;
  size_t n;
  assert(basen::frameLength(STATUS, 4) == sizeof STATUS);
  assert(basen::parseFrame(STATUS, sizeof STATUS, t, d, n) && t == basen::T_STATUS && n == 0x18);
  Reading r;
  Warnings w;
  w.balancing = 5;
  assert(basen::parseStatus(d, n, r, w));
  assert(near(r.amps, -6.909f) && near(r.volts, 25.606f) && near(r.remainAh, 15.669f) && r.soc == 14);
  assert(r.nCellTemps == 4 && near(r.cellC[0], 18) && near(r.cellC[3], 25));
  assert(w.have && w.prot1 == 0 && w.prot2 == 0 && w.mode == 3 && w.balancing == 5);

  assert(basen::parseFrame(INFO, sizeof INFO, t, d, n) && t == basen::T_INFO);
  assert(basen::parseInfo(d, n, r));
  assert(near(r.designAh, 100.0f) && near(r.fullAh, 106.641f) && r.cycles == 7);

  assert(basen::parseFrame(CELLS, sizeof CELLS, t, d, n) && t == basen::T_CELLS1);
  assert(basen::parseCells(t, d, n, r) == 8 && r.cells == 8);
  assert(near(r.cellV[0], 3.222f) && near(r.cellV[2], 3.224f) && near(r.cellV[7], 3.223f));

  assert(basen::parseFrame(BAL, sizeof BAL, t, d, n) && t == basen::T_BALANCE);
  uint32_t bits = 0;
  assert(basen::parseBalancing(d, n, bits) && bits == 0x00008080u);

  // a broken sum is refused
  uint8_t bad[sizeof STATUS];
  memcpy(bad, STATUS, sizeof bad);
  bad[10] ^= 1;
  assert(!basen::parseFrame(bad, sizeof bad, t, d, n));
  puts("basen frames: all good");
  return 0;
}

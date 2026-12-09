// PC test of the WattCycle frame code with answers captured from a real XDZN battery
// (from qume/wattcycle_ble's tests, MIT). Run: sh tools/test_wattcycle.sh
#include <cassert>
#include <cstdio>
#include <cstring>

#include "../src/wattcycle_proto.h"
using namespace wattcycle;

static const uint8_t WARN[] = {0x7E, 0x00, 0x01, 0x03, 0x00, 0x8D, 0x00, 0x18, 0x04, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00,
                               0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x01, 0x00, 0x00, 0x18, 0x00, 0x00, 0x00,
                               0x1F, 0x91, 0x0D};
static const uint8_t ANALOG[] = {0x7E, 0x00, 0x01, 0x03, 0x00, 0x8C, 0x00, 0x20, 0x04, 0x0C, 0xDE, 0x0C, 0xDD, 0x0C, 0xDF,
                                 0x0C, 0xDA, 0x04, 0x0B, 0x65, 0x0B, 0x70, 0x0B, 0x5A, 0x0B, 0x5A, 0x40, 0x00, 0x05, 0x25,
                                 0x07, 0x2A, 0x0C, 0x44, 0x00, 0x05, 0x0C, 0x44, 0x00, 0x3A, 0x4B, 0x22, 0x0D};
static const uint8_t PRODUCT[] = {0x7E, 0x00, 0x01, 0x03, 0x00, 0x92, 0x00, 0x3C, 0x57, 0x54, 0x31, 0x32, 0x5F, 0x32, 0x30, 0x30,
                                  0x30, 0x34, 0x53, 0x57, 0x31, 0x30, 0x5F, 0x4C, 0x34, 0x34, 0x37, 0x00, 0x20, 0x20, 0x20, 0x20,
                                  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                  0x36, 0x30, 0x30, 0x31, 0x36, 0x30, 0x31, 0x36, 0x32, 0x30, 0x37, 0x32, 0x37, 0x30, 0x30, 0x30,
                                  0x31, 0x00, 0x00, 0x00, 0x52, 0xAA, 0x0D};

static bool near(float a, float b) { return a - b < 0.001f && b - a < 0.001f; }

int main() {
  assert(crc16(WARN, sizeof WARN - 3) == 0x1F91);
  uint8_t req[11];
  assert(buildRead(0x7E, DP_ANALOG, req) == 11);
  assert(req[0] == 0x7E && req[3] == 0x03 && req[5] == 0x8C && req[10] == 0x0D);
  assert(frameLength(ANALOG, 8) == sizeof ANALOG);

  uint16_t dp;
  const uint8_t* d;
  size_t n;
  assert(parseFrame(ANALOG, sizeof ANALOG, dp, d, n) && dp == DP_ANALOG && n == 32);
  Reading r;
  assert(parseAnalog(d, n, r));
  assert(r.cells == 4 && near(r.cellV[0], 3.294f) && near(r.cellV[3], 3.290f));
  assert(near(r.mosC, 18.7f) && near(r.pcbC, 19.8f) && r.nCellTemps == 2 && near(r.cellC[1], 17.6f));
  assert(near(r.amps, 0) && near(r.volts, 13.17f) && near(r.remainAh, 183.4f) && near(r.fullAh, 314));
  assert(r.cycles == 5 && near(r.designAh, 314) && near(r.soc, 58));

  assert(parseFrame(WARN, sizeof WARN, dp, d, n) && dp == DP_WARNING);
  Warnings w;
  assert(parseWarnings(d, n, w) && w.have && w.prot1 == 0 && w.prot2 == 0 && w.fault == 0 && w.balancing == 0);

  assert(parseFrame(PRODUCT, sizeof PRODUCT, dp, d, n) && dp == DP_PRODUCT);
  Product p;
  assert(parseProduct(d, n, p));
  assert(!strcmp(p.firmware, "WT12_20004SW10_L447") && !strcmp(p.serial, "60016016207270001"));

  uint8_t bad[sizeof ANALOG];
  memcpy(bad, ANALOG, sizeof bad);
  bad[12] ^= 1;
  assert(!parseFrame(bad, sizeof bad, dp, d, n));
  printf("wattcycle frames: all good (%.2f V, %.0f%%, cells %.3f..%.3f, fw %s, maker '%s', serial %s)\n", r.volts, r.soc, r.cellV[3],
         r.cellV[2], p.firmware, p.maker, p.serial);
  return 0;
}

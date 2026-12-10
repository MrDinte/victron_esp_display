// PC test of the Govee and Inkbird advert decoding with adverts captured from real sensors
// (from the govee-ble and inkbird-ble projects' tests, MIT). Run: sh tools/test_wattcycle.sh
#include <cassert>
#include <cstdio>
#include <cstring>

#include "../src/thermo_proto.h"
using namespace thermo;

static bool near(float a, float b) { return a - b < 0.01f && b - a < 0.01f; }

static Reading mfg(std::initializer_list<uint8_t> b) {
  uint8_t d[32];
  size_t n = 0;
  for (uint8_t x : b) d[n++] = x;
  return parseMfg(d, n);
}

int main() {
  // H5075 "GVH5075_DBF8": 21.6 C, 49.8 %, battery 100
  Reading r = mfg({0x88, 0xEC, 0x00, 0x03, 0x4D, 0xB2, 0x64, 0x00});
  assert(r.ok && near(r.tempC, 21.6f) && near(r.humidity, 49.8f) && r.battery == 100);
  r = mfg({0x88, 0xEC, 0x00, 0x03, 0x0F, 0xC9, 0x35, 0x00});
  assert(r.ok && near(r.tempC, 20.0f) && near(r.humidity, 64.9f) && r.battery == 53);
  // a reading no thermometer gives (-393 C) is dropped
  assert(!mfg({0x88, 0xEC, 0x00, 0xBC, 0x00, 0x04, 0x3E, 0x27}).ok);
  // below zero: -5.3 C, 81.2 % (0x80 | 53812)
  r = mfg({0x88, 0xEC, 0x00, 0x80, 0xD2, 0x34, 0x50, 0x00});
  assert(r.ok && near(r.tempC, -5.3f) && near(r.humidity, 81.2f) && r.battery == 80);
  // error bit on the battery byte
  assert(!mfg({0x88, 0xEC, 0x00, 0x03, 0x4D, 0xB2, 0xE4, 0x00}).ok);
  // H5100 "GVH5100_7738": 21.4 C, 61.2 %, 100
  r = mfg({0x01, 0x00, 0x01, 0x01, 0x03, 0x46, 0x54, 0x64});
  assert(r.ok && near(r.tempC, 21.4f) && near(r.humidity, 61.2f) && r.battery == 100);
  // GV5179 "GV5179_6319": 24.2 C, 45.2 %
  r = mfg({0x01, 0x00, 0x01, 0x01, 0x03, 0xB3, 0x14, 0x64});
  assert(r.ok && near(r.tempC, 24.2f) && near(r.humidity, 45.2f));
  // H5074 "Govee_H5074_5FF4": 25.34 C, 47.96 %, 100
  r = mfg({0x88, 0xEC, 0x00, 0xE6, 0x09, 0xBC, 0x12, 0x64, 0x02});
  assert(r.ok && near(r.tempC, 25.34f) && near(r.humidity, 47.96f) && r.battery == 100);
  // H5179 "Govee_H5179_3CD5": 25.7 C, 17.0 %, 100
  r = mfg({0x01, 0x88, 0xEC, 0x00, 0x01, 0x01, 0x0A, 0x0A, 0xA4, 0x06, 0x64});
  assert(r.ok && near(r.tempC, 25.7f) && near(r.humidity, 17.0f) && r.battery == 100);
  // not Govee: Apple iBeacon, and a Govee light's 0x8843 frame
  assert(!mfg({0x4C, 0x00, 0x02, 0x15, 0x49, 0x4E}).ok);
  assert(!mfg({0x43, 0x88, 0xEC, 0x00, 0x01, 0x01, 0x01, 0x11}).ok);

  // a whole scan response: name, an iBeacon, then the Govee data
  const uint8_t adv[] = {0x0D, 0x09, 'G', 'V', 'H', '5', '0', '7', '5', '_', '2', '7', '6', '2',
                         0x06, 0xFF, 0x4C, 0x00, 0x02, 0x15, 0x49,
                         0x09, 0xFF, 0x88, 0xEC, 0x00, 0x03, 0x4D, 0xB2, 0x64, 0x00};
  char name[24];
  r = parseAdvert(adv, sizeof adv, name, sizeof name);
  assert(r.ok && near(r.tempC, 21.6f) && !strcmp(name, "GVH5075_2762"));
  assert(isThermoName(name) && modelOf(name) == "H5075");
  assert(modelOf("Govee_H5179_3CD5") == "H5179" && modelOf("GV5179_6319") == "GV5179" && !isThermoName("XDZN_001_EF2F"));
  const uint8_t broken[] = {0x05, 0x09, 'G', 'V'};  // a field longer than the packet
  r = parseAdvert(broken, sizeof broken, name, sizeof name);
  assert(!r.ok && !name[0]);

  // Inkbird IBS-TH2 ("tps", temperature only): 21.2 C, no humidity, battery 13 %
  const uint8_t tps[] = {0x04, 0x09, 't', 'p', 's', 0x0A, 0xFF, 0x48, 0x08, 0x00, 0x00, 0x00, 0xC6, 0x6E, 0x0D, 0x06};
  r = parseAdvert(tps, sizeof tps, name, sizeof name);
  assert(r.ok && near(r.tempC, 21.2f) && r.humidity != r.humidity && r.battery == 13 && !strcmp(name, "tps"));
  assert(isThermoName("tps") && modelOf("tps") == "IBS-TH2" && !strcmp(brandOf("tps"), "Inkbird") && !strcmp(brandOf("GVH5075_1"), "Govee"));
  // IBS-TH ("sps"): 20.44 C, 48.07 %, 86 %; the name heard in an earlier packet
  const uint8_t sps[] = {0x0A, 0xFF, 0xFC, 0x07, 0xC7, 0x12, 0x00, 0xC8, 0x3D, 0x56, 0x06};
  r = parseAdvert(sps, sizeof sps, name, sizeof name, "sps");
  assert(r.ok && near(r.tempC, 20.44f) && near(r.humidity, 48.07f) && r.battery == 86 && !name[0]);
  // the same bytes from a device not called sps/tps are not a Govee reading either
  assert(!parseAdvert(sps, sizeof sps, name, sizeof name).ok);
  // below zero: -4.4 C (0xFE48)
  const uint8_t cold[] = {0x48, 0xFE, 0x10, 0x27, 0x00, 0x00, 0x00, 0x50, 0x06};
  r = parseInkbird(cold, sizeof cold);
  assert(r.ok && near(r.tempC, -4.4f) && near(r.humidity, 100.0f) && r.battery == 80);

  // the saved-sensors setting
  auto v = parseSaved("A4:C1:38:DD:DB:F8=Fridge=1;a4:c1:38:00:11:22=Out;side=2;bad=x=1;a4:c1:38:dd:db:f8=again=2");
  assert(v.size() == 2 && v[0].addr == "a4:c1:38:dd:db:f8" && v[0].name == "Fridge" && v[0].type == TYPE_FRIDGE);
  assert(v[1].name == "Out" && v[1].type == TYPE_GENERIC);
  v[1].name = " In=si;de ";
  assert(formatSaved(v) == "a4:c1:38:dd:db:f8=Fridge=1;a4:c1:38:00:11:22=Inside=2");
  assert(parseSaved(formatSaved(v)).size() == 2 && parseSaved("").empty());
  printf("thermometer adverts: all good\n");
  return 0;
}

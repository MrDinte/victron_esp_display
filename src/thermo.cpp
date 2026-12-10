// Bluetooth thermometers heard nearby (see thermo.h).
#include "thermo.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "compat.h"

namespace thermo {

static constexpr int TABLE = 16;
static std::mutex lock;
static Sensor table[TABLE];

void heard(const char* addr, int rssi, const uint8_t* adv, size_t len) {
  char name[24];
  const uint32_t now = millis() | 1;
  std::lock_guard<std::mutex> g(lock);
  Sensor* s = nullptr;
  for (Sensor& x : table)
    if (!strcmp(x.addr, addr)) s = &x;
  // an Inkbird is only known by its name, which may have come in an earlier packet
  const Reading r = parseAdvert(adv, len, name, sizeof name, s ? s->name : "");
  if (!r.ok && !isThermoName(name)) return;
  if (!s) {
    // a free row, or the one not heard for longest
    s = &table[0];
    for (Sensor& x : table) {
      if (!x.addr[0]) {
        s = &x;
        break;
      }
      if ((int32_t)(x.heardMs - s->heardMs) < 0) s = &x;
    }
    *s = Sensor();
    snprintf(s->addr, sizeof s->addr, "%s", addr);
  }
  s->rssi = rssi;
  s->heardMs = now;
  if (name[0]) snprintf(s->name, sizeof s->name, "%s", name);
  if (r.ok) {
    s->tempC = r.tempC;
    s->humidity = r.humidity;
    s->battery = r.battery;
    s->updatedMs = now;
  }
}

std::vector<Sensor> list() {
  std::vector<Sensor> v;
  {
    std::lock_guard<std::mutex> g(lock);
    for (const Sensor& x : table)
      if (x.addr[0] && x.updatedMs) v.push_back(x);
  }
  std::sort(v.begin(), v.end(), [](const Sensor& a, const Sensor& b) { return a.rssi > b.rssi; });
  return v;
}

bool find(const char* addr, Sensor& out) {
  std::lock_guard<std::mutex> g(lock);
  for (const Sensor& x : table)
    if (!strcmp(x.addr, addr)) {
      out = x;
      return true;
    }
  return false;
}

}  // namespace thermo

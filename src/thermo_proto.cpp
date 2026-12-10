// Govee and Inkbird advert decoding (see thermo_proto.h).
#include "thermo_proto.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>

namespace thermo {

static bool packed(const uint8_t* p, uint8_t batt, Reading& r) {
  uint32_t v = (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
  const bool below = v & 0x800000;
  v &= 0x7FFFFF;
  float t = (float)(v / 1000) / 10.0f;
  if (below) t = -t;
  r.tempC = t;
  r.humidity = (float)(v % 1000) / 10.0f;
  r.battery = batt & 0x7F;
  return !(batt & 0x80);
}

static bool hundredths(const uint8_t* p, Reading& r) {
  const int16_t t = (int16_t)(p[0] | p[1] << 8);
  const uint16_t h = (uint16_t)(p[2] | p[3] << 8);
  r.tempC = t / 100.0f;
  r.humidity = h / 100.0f;
  r.battery = p[4];
  return true;
}

Reading parseMfg(const uint8_t* mfg, size_t len) {
  Reading r;
  if (len < 3) return r;
  const uint16_t id = (uint16_t)(mfg[0] | mfg[1] << 8);
  const uint8_t* d = mfg + 2;
  const size_t n = len - 2;
  bool good = false;
  if (id == 0xEC88 && n == 6) good = packed(d + 1, d[4], r);
  else if (id == 0x0001 && n == 6) good = packed(d + 2, d[5], r);
  else if (id == 0x0001 && n == 9 && d[2] == 0) good = packed(d + 3, d[6], r);
  else if (id == 0xEC88 && (n == 7 || n == 9)) good = hundredths(d + 1, r);
  else if (id == 0x8801 && n == 9) good = hundredths(d + 4, r);
  else return r;
  // a sensor that says it has a problem, or values no thermometer gives
  r.ok = good && r.tempC >= -40 && r.tempC <= 100 && r.humidity >= 0 && r.humidity <= 100 && r.battery <= 100;
  return r;
}

Reading parseInkbird(const uint8_t* d, size_t len) {
  Reading r;
  if (len != 9) return r;
  const int16_t t = (int16_t)(d[0] | d[1] << 8);
  const uint16_t h = (uint16_t)(d[2] | d[3] << 8);
  r.tempC = t / 100.0f;
  r.humidity = h == 0 || h == 0xFFFF ? NAN : h / 100.0f;
  r.battery = d[7];
  r.ok = r.tempC >= -40 && r.tempC <= 100 && (std::isnan(r.humidity) || r.humidity <= 100) && r.battery <= 100;
  return r;
}

Reading parseAdvert(const uint8_t* adv, size_t len, char* name, size_t nameSize, const char* knownName) {
  Reading best;
  char own[24] = "";
  // the name first (it can come after the data in the packet)
  for (size_t i = 0; i < len;) {
    const size_t fl = adv[i];
    if (!fl || i + 1 + fl > len) break;
    const uint8_t type = adv[i + 1];
    if (type == 0x08 || type == 0x09) {
      const size_t vl = fl - 1, k = vl < sizeof own - 1 ? vl : sizeof own - 1;
      memcpy(own, adv + i + 2, k);
      own[k] = 0;
    }
    i += 1 + fl;
  }
  if (name && nameSize) snprintf(name, nameSize, "%s", own);
  const bool inkbird = isInkbirdName(own[0] ? own : knownName);
  for (size_t i = 0; i < len;) {
    const size_t fl = adv[i];
    if (!fl || i + 1 + fl > len) break;
    if (adv[i + 1] == 0xFF && !best.ok)  // there can be more than one (an iBeacon too)
      best = inkbird ? parseInkbird(adv + i + 2, fl - 1) : parseMfg(adv + i + 2, fl - 1);
    i += 1 + fl;
  }
  return best;
}

bool isInkbirdName(const char* n) { return n && (!strcmp(n, "tps") || !strcmp(n, "sps")); }

bool isThermoName(const char* n) {
  return n && (isInkbirdName(n) || !strncmp(n, "GVH5", 4) || !strncmp(n, "GV5", 3) || !strncmp(n, "Govee_H5", 8) || !strncmp(n, "B5178", 5));
}

const char* brandOf(const char* n) { return isInkbirdName(n) ? "Inkbird" : "Govee"; }

std::string modelOf(const char* n) {
  if (!n) return "";
  if (!strcmp(n, "tps")) return "IBS-TH2";
  if (!strcmp(n, "sps")) return "IBS-TH";
  const char* p = strstr(n, "H5");
  if (!p) p = strstr(n, "V5") ? strstr(n, "V5") + 1 : nullptr;
  if (!p) return "";
  std::string m = p[0] == '5' ? "GV" : "";
  for (int i = 0; p[i] && i < 6 && isalnum((unsigned char)p[i]); i++) m += p[i];
  return m;
}

std::string cleanName(const std::string& s) {
  std::string o;
  for (char c : s)
    if (c != '=' && c != ';' && (unsigned char)c >= 32 && o.size() < 20) o += c;
  while (!o.empty() && o.back() == ' ') o.pop_back();
  while (!o.empty() && o.front() == ' ') o.erase(0, 1);
  return o;
}

std::vector<Saved> parseSaved(const std::string& s) {
  std::vector<Saved> out;
  size_t p = 0;
  while (p < s.size() && (int)out.size() < MAX_SENSORS) {
    size_t e = s.find(';', p);
    if (e == std::string::npos) e = s.size();
    const std::string item = s.substr(p, e - p);
    p = e + 1;
    const size_t a = item.find('=');
    Saved x;
    x.addr = item.substr(0, a);
    for (char& c : x.addr) c = (char)tolower((unsigned char)c);
    unsigned b[6];
    if (x.addr.size() != 17 || sscanf(x.addr.c_str(), "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) continue;
    if (a != std::string::npos) {
      const size_t t = item.find('=', a + 1);
      x.name = cleanName(item.substr(a + 1, t == std::string::npos ? std::string::npos : t - a - 1));
      if (t != std::string::npos) {
        const int ty = atoi(item.c_str() + t + 1);
        x.type = ty >= 0 && ty <= 2 ? ty : TYPE_GENERIC;
      }
    }
    bool dup = false;
    for (const Saved& o : out) dup = dup || o.addr == x.addr;
    if (!dup) out.push_back(x);
  }
  return out;
}

std::string formatSaved(const std::vector<Saved>& v) {
  std::string s;
  for (size_t i = 0; i < v.size() && (int)i < MAX_SENSORS; i++)
    s += (i ? ";" : "") + v[i].addr + "=" + cleanName(v[i].name) + "=" + std::to_string(v[i].type);
  return s;
}

}  // namespace thermo

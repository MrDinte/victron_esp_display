// WattCycle (XDZN) battery BMS over Bluetooth: frames and what's in them.
// Plain C++ so it can be tested on a PC (tools/test_wattcycle.sh).
//
// Protocol notes from qume/wattcycle_ble's PROTOCOL.md (MIT; reverse-engineered from the
// WattCycle Android app). No code was copied. In short:
//   GATT service FFF0: write commands to FFF2, answers come as notifications on FFF1,
//   and "HiLink" must be written to FFFA once after connecting (no pairing).
//   Request: HEAD(7E or 1E) VER ADDR(01) FUNC(03) START(2) COUNT(2) [info 7] CRC16(2) TAIL(0D)
//   Answer:  HEAD VER ADDR FUNC START(2) LEN(2) DATA(LEN) CRC16(2) 0D, so LEN + 11 bytes in all,
//            split over several notifications. Big-endian. CRC = Modbus CRC16.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace wattcycle {

constexpr int MAX_CELLS = 16;
constexpr int MAX_CELL_TEMPS = 4;

/** Data points (START address of a read). */
enum : uint16_t { DP_ANALOG = 0x8C, DP_WARNING = 0x8D, DP_PRODUCT = 0x92 };

/** What one battery's BMS reported. NAN / -1 = not known. */
struct Reading {
  int cells = 0;
  float cellV[MAX_CELLS];
  float mosC = NAN, pcbC = NAN;
  int nCellTemps = 0;
  float cellC[MAX_CELL_TEMPS];
  float amps = NAN;          // + charging
  float volts = NAN;
  float remainAh = NAN, fullAh = NAN, designAh = NAN;
  int cycles = -1;
  float soc = NAN, soh = NAN;
  float ttgMin = NAN;        // the BMS's own time left
  Reading() {
    for (float& v : cellV) v = NAN;
    for (float& v : cellC) v = NAN;
  }
};

/** Warning Info (0x8D): protection, fault and warning bits, and which cells balance. */
struct Warnings {
  bool have = false;
  uint8_t prot1 = 0;    // bit 0 cell over-voltage, 1 cell under-voltage, 2 pack over-voltage, 3 pack under-voltage,
                        // 4 charge over-current, 5 discharge over-current, 6 hardware/short, 7 charge voltage high
  uint8_t prot2 = 0;    // bit 0 charge hot, 1 discharge hot, 2 charge cold, 3 discharge cold, 4 MOS hot,
                        // 5 ambient hot, 6 ambient cold
  uint8_t fault = 0;    // bit 0 cell, 1 charge MOS, 2 discharge MOS, 3 temperature sensor
  uint8_t warn1 = 0, warn2 = 0;  // same meanings as prot1/prot2, as early warnings
  uint8_t mode = 0;
  uint32_t balancing = 0;        // bit per cell
};

/** Product Info (0x92). */
struct Product {
  char firmware[21] = "";
  char maker[21] = "";
  char serial[21] = "";
};

uint16_t crc16(const uint8_t* d, size_t n);
/** A read request for `dp` with frame head 0x7E or 0x1E. Returns its length (11). */
size_t buildRead(uint8_t head, uint16_t dp, uint8_t* out);
/** Length of the whole answer, from its first 8 bytes (0 = not an answer). */
size_t frameLength(const uint8_t* d, size_t n);
/** Checks a whole answer (head, tail, CRC, length). On success `dp`, `data` and `len` describe it. */
bool parseFrame(const uint8_t* d, size_t n, uint16_t& dp, const uint8_t*& data, size_t& len);
bool parseAnalog(const uint8_t* d, size_t n, Reading& out);
bool parseWarnings(const uint8_t* d, size_t n, Warnings& out);
bool parseProduct(const uint8_t* d, size_t n, Product& out);

}  // namespace wattcycle

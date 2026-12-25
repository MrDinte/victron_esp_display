// Basen / Tianpower battery BMS over Bluetooth: frames and what's in them. Roamer SMART2 / SMART3 batteries
// (Bluetooth names like "RoamXD-...", service FA00) use it, not JBD's (another VicTouch user, 2026-12-25).
// Plain C++ so it can be tested on a PC (tools/test_wattcycle.sh). Answers go into the same Reading /
// Warnings / Product as a WattCycle's, so the bridge sends them the same way.
//
// Protocol as documented by syssi/esphome-basen-bms (Apache-2.0; docs/protocol-design.md, its sample frames
// are the PC test's vectors; this code is written from the description):
//   GATT service FA00: requests are written (no response) to FA02, answers come as notifications on FA01.
//   Frame: 3A|3B, 16 (address), TYPE, LEN, DATA(LEN), SUM(2, little-endian), 0D 0A. SUM = the plain sum of
//   address, type, len and data. Little-endian values. A read is the frame with one data byte 00.
//   0x2A status, 0x2B general info, 0x24/0x25 cell voltages 1-12 / 13-24, 0xFE balancing.
#pragma once

#include <cstddef>
#include <cstdint>

#include "wattcycle_proto.h"

namespace basen {

enum : uint8_t { T_CELLS1 = 0x24, T_CELLS2 = 0x25, T_STATUS = 0x2A, T_INFO = 0x2B, T_BALANCE = 0xFE };

/** A read request for `type`. Returns its length (9). */
size_t buildRead(uint8_t type, uint8_t* out);
/** Length of the whole answer, from its first 4 bytes (0 = not an answer). */
size_t frameLength(const uint8_t* d, size_t n);
/** Checks a whole answer (start, end, sum). On success `type`, `data` and `len` describe it. */
bool parseFrame(const uint8_t* d, size_t n, uint8_t& type, const uint8_t*& data, size_t& len);
/** Status (0x2A): current, voltage, 4 temperatures, Ah left, SOC; protection / warning / MOS bits into `w`
 *  the WattCycle way (balancing stays as it was). */
bool parseStatus(const uint8_t* d, size_t n, wattcycle::Reading& r, wattcycle::Warnings& w);
/** General info (0x2B): design and real capacity, cycles. */
bool parseInfo(const uint8_t* d, size_t n, wattcycle::Reading& r);
/** Cell voltages (0x24 = cells 1-12, 0x25 = 13-24). Returns how many cells in this answer are > 0. */
int parseCells(uint8_t type, const uint8_t* d, size_t n, wattcycle::Reading& r);
/** Balancing (0xFE): a bit per cell. */
bool parseBalancing(const uint8_t* d, size_t n, uint32_t& bits);

}  // namespace basen

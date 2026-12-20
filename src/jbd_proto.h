// JBD ("Jiabaida", Xiaoxiang) battery BMS over Bluetooth: frames and what's in them. Used by Roamer
// batteries (owner, 2026-12-20) and many others. Plain C++ so it can be tested on a PC
// (tools/test_wattcycle.sh). The answers are put into the same Reading / Warnings / Product as a
// WattCycle's, so the bridge sends both the same way.
//
// Protocol (JBD's published UART/BLE protocol; also documented by syssi/esphome-jbd-bms, no code copied):
//   GATT service FF00: write requests to FF02, answers come as notifications on FF01. No pairing or key.
//   Read:   DD A5 CMD 00 CHK(2) 77, CHK = 0x10000 - (CMD + LEN + data bytes)
//   Answer: DD CMD STATUS LEN DATA(LEN) CHK(2) 77, so LEN + 7 bytes, CHK = 0x10000 - (STATUS + LEN + data).
//   Big-endian. STATUS 0 = fine. 0x03 basic info, 0x04 cell voltages, 0x05 the BMS's name.
#pragma once

#include <cstddef>
#include <cstdint>

#include "wattcycle_proto.h"

namespace jbd {

enum : uint8_t { CMD_BASIC = 0x03, CMD_CELLS = 0x04, CMD_NAME = 0x05 };

/** A read request for `cmd`. Returns its length (7). */
size_t buildRead(uint8_t cmd, uint8_t* out);
/** Length of the whole answer, from its first 4 bytes (0 = not an answer). */
size_t frameLength(const uint8_t* d, size_t n);
/** Checks a whole answer (start, end, checksum, status). On success `cmd`, `data` and `len` describe it. */
bool parseFrame(const uint8_t* d, size_t n, uint8_t& cmd, const uint8_t*& data, size_t& len);
/** Basic info (0x03): voltage, current, capacity, cycles, SOC, temperatures, cell count (cell voltages
 *  stay as they were), and the protection and balancing bits put the WattCycle way into `w`. */
bool parseBasic(const uint8_t* d, size_t n, wattcycle::Reading& r, wattcycle::Warnings& w);
/** Cell voltages (0x04). */
bool parseCells(const uint8_t* d, size_t n, wattcycle::Reading& r);
/** The BMS's name (0x05), e.g. "SP04S034-L4S-200A", into p.firmware. */
bool parseName(const uint8_t* d, size_t n, wattcycle::Product& p);

}  // namespace jbd

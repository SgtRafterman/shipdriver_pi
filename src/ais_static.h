// AIS static-data decoder for ship dimensions (A, B, C, D).
// Pure C++ (no wxWidgets) so it can be unit tested on its own.
//
// Handles !AIVDM / !AIVDO sentences, multipart assembly, and
// message types 5 (Class A static), 19 (Class B extended) and 24 part B
// (Class B static data report).
#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

struct ShipDims {
  int a = 0;  // antenna -> bow (m)
  int b = 0;  // antenna -> stern (m)
  int c = 0;  // antenna -> port (m)
  int d = 0;  // antenna -> starboard (m)
  int length() const { return a + b; }
  int beam() const { return c + d; }
  bool valid() const {
    // AIS "not available" is 0; 511 / 63 mean "511 m or more" / "63 m or more".
    return a + b > 0 && c + d > 0 && length() >= beam();
  }
};

class AisStaticDecoder {
public:
  // Feed one NMEA sentence. Returns true if dimensions were updated.
  bool Feed(const std::string& sentence);

  // Look up dimensions for an MMSI. Returns false if unknown/invalid.
  bool Get(uint32_t mmsi, ShipDims& out) const;

  size_t Size() const;

  // Own ship, from !AIVDO sentences output by our own transponder.
  // Any VDO message reveals our MMSI; if it changes (new ship), the
  // stored own dimensions are discarded until the new ship's static
  // report arrives.
  bool GetOwn(ShipDims& out) const;
  uint32_t OwnMmsi() const;

  // Exposed for testing.
  static bool ChecksumOk(const std::string& s);
  bool DecodePayload(const std::vector<uint8_t>& bits, bool own = false);

private:
  struct Partial {
    int total = 0;
    std::vector<std::string> parts;
  };
  std::map<std::string, Partial> partials_;  // key: seqid + channel
  std::map<uint32_t, ShipDims> dims_;
  uint32_t ownMmsi_ = 0;
  ShipDims ownDims_;
  bool hasOwnDims_ = false;
  mutable std::mutex mtx_;
};

// Bit helpers (exposed for tests).
std::vector<uint8_t> AisPayloadToBits(const std::string& payload, int fillBits);
uint32_t AisGetUInt(const std::vector<uint8_t>& bits, size_t start, size_t len);

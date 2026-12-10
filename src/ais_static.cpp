#include "ais_static.h"

#include <cstdlib>
#include <sstream>

static std::vector<std::string> Split(const std::string& s, char sep) {
  std::vector<std::string> out;
  std::string cur;
  for (char ch : s) {
    if (ch == sep) {
      out.push_back(cur);
      cur.clear();
    } else {
      cur.push_back(ch);
    }
  }
  out.push_back(cur);
  return out;
}

bool AisStaticDecoder::ChecksumOk(const std::string& s) {
  size_t star = s.find('*');
  if (s.empty() || star == std::string::npos || star + 3 > s.size())
    return false;
  uint8_t cs = 0;
  for (size_t i = 1; i < star; ++i) cs ^= static_cast<uint8_t>(s[i]);
  unsigned int given = 0;
  std::istringstream iss(s.substr(star + 1, 2));
  iss >> std::hex >> given;
  if (iss.fail()) return false;
  return cs == given;
}

std::vector<uint8_t> AisPayloadToBits(const std::string& payload, int fillBits) {
  std::vector<uint8_t> bits;
  bits.reserve(payload.size() * 6);
  for (char ch : payload) {
    int v = static_cast<int>(ch) - 48;
    if (v > 40) v -= 8;
    if (v < 0 || v > 63) return {};
    for (int b = 5; b >= 0; --b) bits.push_back((v >> b) & 1);
  }
  if (fillBits > 0 && fillBits <= 5 && bits.size() >= (size_t)fillBits)
    bits.resize(bits.size() - fillBits);
  return bits;
}

uint32_t AisGetUInt(const std::vector<uint8_t>& bits, size_t start, size_t len) {
  uint32_t v = 0;
  for (size_t i = 0; i < len; ++i) {
    v <<= 1;
    if (start + i < bits.size()) v |= bits[start + i];
  }
  return v;
}

bool AisStaticDecoder::Feed(const std::string& raw) {
  std::string s = raw;
  while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' '))
    s.pop_back();
  // Strip optional NMEA 4.10 tag block: \...\!AIVDM
  if (!s.empty() && s[0] == '\\') {
    size_t p = s.find('\\', 1);
    if (p == std::string::npos) return false;
    s = s.substr(p + 1);
  }
  if (s.size() < 15 || s[0] != '!') return false;
  std::string talker = s.substr(3, 3);
  if (talker != "VDM" && talker != "VDO") return false;
  if (!ChecksumOk(s)) return false;

  std::string body = s.substr(1, s.find('*') - 1);
  auto f = Split(body, ',');
  if (f.size() < 7) return false;

  int total = std::atoi(f[1].c_str());
  int num = std::atoi(f[2].c_str());
  const std::string& seq = f[3];
  const std::string& chan = f[4];
  const std::string& payload = f[5];
  int fill = std::atoi(f[6].c_str());
  if (total < 1 || num < 1 || num > total || total > 9) return false;

  std::string full;
  {
    std::lock_guard<std::mutex> lk(mtx_);
    if (total == 1) {
      full = payload;
    } else {
      std::string key = seq + "/" + chan;
      Partial& p = partials_[key];
      if (num == 1 || p.total != total) {
        p.total = total;
        p.parts.assign(total, std::string());
      }
      p.parts[num - 1] = payload;
      if (num != total) return false;
      for (auto& part : p.parts) {
        if (part.empty()) {
          partials_.erase(key);
          return false;
        }
        full += part;
      }
      partials_.erase(key);
    }
  }

  auto bits = AisPayloadToBits(full, fill);
  if (bits.size() < 38) return false;
  return DecodePayload(bits, talker == "VDO");
}

bool AisStaticDecoder::DecodePayload(const std::vector<uint8_t>& bits,
                                     bool own) {
  uint32_t type = AisGetUInt(bits, 0, 6);
  uint32_t mmsi = AisGetUInt(bits, 8, 30);

  if (own && mmsi != 0) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (mmsi != ownMmsi_) {  // new ship (or first message)
      ownMmsi_ = mmsi;
      hasOwnDims_ = false;
    }
  }
  ShipDims d;
  size_t off = 0;

  switch (type) {
    case 5:
      if (bits.size() < 270) return false;
      off = 240;
      break;
    case 19:
      if (bits.size() < 301) return false;
      off = 271;
      break;
    case 24: {
      if (bits.size() < 162) return false;
      uint32_t part = AisGetUInt(bits, 38, 2);
      if (part != 1) return false;  // only part B carries dimensions
      // Auxiliary craft (MMSI 98xxxxxxx) put the mothership MMSI here.
      if (mmsi / 10000000 == 98) return false;
      off = 132;
      break;
    }
    default:
      return false;
  }

  d.a = (int)AisGetUInt(bits, off, 9);
  d.b = (int)AisGetUInt(bits, off + 9, 9);
  d.c = (int)AisGetUInt(bits, off + 18, 6);
  d.d = (int)AisGetUInt(bits, off + 24, 6);
  if (!d.valid()) return false;

  std::lock_guard<std::mutex> lk(mtx_);
  if (own) {
    ownDims_ = d;
    hasOwnDims_ = true;
  } else {
    dims_[mmsi] = d;
  }
  return true;
}

bool AisStaticDecoder::GetOwn(ShipDims& out) const {
  std::lock_guard<std::mutex> lk(mtx_);
  if (!hasOwnDims_) return false;
  out = ownDims_;
  return true;
}

uint32_t AisStaticDecoder::OwnMmsi() const {
  std::lock_guard<std::mutex> lk(mtx_);
  return ownMmsi_;
}

bool AisStaticDecoder::Get(uint32_t mmsi, ShipDims& out) const {
  std::lock_guard<std::mutex> lk(mtx_);
  auto it = dims_.find(mmsi);
  if (it == dims_.end()) return false;
  out = it->second;
  return true;
}

size_t AisStaticDecoder::Size() const {
  std::lock_guard<std::mutex> lk(mtx_);
  return dims_.size();
}

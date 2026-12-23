// XXH64 (xxHash, 64 bits), by which a .hrt file is known to be whole and the packages it was
// compiled with to be the ones loaded. It is no proof against someone who means to make two files
// of one hash.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace hydroid::res::detail {

inline uint64_t xxh64(const char* data, size_t size, uint64_t seed = 0) {
  constexpr uint64_t k1 = 0x9e3779b185ebca87u;
  constexpr uint64_t k2 = 0xc2b2ae3d27d4eb4fu;
  constexpr uint64_t k3 = 0x165667b19e3779f9u;
  constexpr uint64_t k4 = 0x85ebca77c2b2ae63u;
  constexpr uint64_t k5 = 0x27d4eb2f165667c5u;
  const auto rotl = [](uint64_t x, int by) { return (x << by) | (x >> (64 - by)); };
  const auto read64 = [](const char* p) {
    uint64_t x;
    std::memcpy(&x, p, sizeof x);
    return x;
  };
  const auto round = [&](uint64_t lane, uint64_t in) { return rotl(lane + in * k2, 31) * k1; };

  const char* const end = data + size;
  uint64_t h = seed + k5;
  if (size >= 32) {
    uint64_t lanes[4] = {seed + k1 + k2, seed + k2, seed, seed - k1};
    for (; end - data >= 32; data += 32) {
      for (int i = 0; i < 4; i++) lanes[i] = round(lanes[i], read64(data + 8 * i));
    }
    h = rotl(lanes[0], 1) + rotl(lanes[1], 7) + rotl(lanes[2], 12) + rotl(lanes[3], 18);
    for (const uint64_t lane : lanes) h = (h ^ round(0, lane)) * k1 + k4;
  }
  h += size;
  for (; end - data >= 8; data += 8) h = rotl(h ^ round(0, read64(data)), 27) * k1 + k4;
  if (end - data >= 4) {
    uint32_t x;
    std::memcpy(&x, data, sizeof x);
    h = rotl(h ^ (x * k1), 23) * k2 + k3;
    data += 4;
  }
  for (; data != end; data++) h = rotl(h ^ (static_cast<unsigned char>(*data) * k5), 11) * k1;
  h ^= h >> 33;
  h *= k2;
  h ^= h >> 29;
  h *= k3;
  return h ^ (h >> 32);
}

}  // namespace hydroid::res::detail

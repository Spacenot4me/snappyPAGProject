// Little-endian integers of up to four bytes, as used in frame headers.
#ifndef PSNAPPY_LITTLE_ENDIAN_H_
#define PSNAPPY_LITTLE_ENDIAN_H_

#include <cstdint>

namespace psnappy {

inline uint32_t LoadLittleEndian(const char* p, int bytes) {
  uint32_t value = 0;
  for (int i = 0; i < bytes; ++i) {
    value |= static_cast<uint32_t>(static_cast<unsigned char>(p[i])) << (8 * i);
  }
  return value;
}

inline void StoreLittleEndian(uint32_t value, int bytes, char* p) {
  for (int i = 0; i < bytes; ++i) p[i] = static_cast<char>(value >> (8 * i));
}

}  // namespace psnappy

#endif  // PSNAPPY_LITTLE_ENDIAN_H_

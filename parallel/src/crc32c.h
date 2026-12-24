// CRC-32C, the checksum of the Snappy framing format.
#ifndef PSNAPPY_CRC32C_H_
#define PSNAPPY_CRC32C_H_

#include <cstddef>
#include <cstdint>

namespace psnappy {

uint32_t Crc32c(const char* data, size_t size);

// The form in which the framing format stores a checksum.
uint32_t MaskCrc32c(uint32_t crc);

}  // namespace psnappy

#endif  // PSNAPPY_CRC32C_H_

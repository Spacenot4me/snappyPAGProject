#include "batch_worker.h"

#include <algorithm>
#include <utility>

#include "framing.h"

namespace psnappy {

Compressor::Compressor(const InputFile& input, uint64_t file_size,
                       const BatchPlan& plan, uint32_t chunk_size)
    : input_(input),
      file_size_(file_size),
      plan_(plan),
      chunk_size_(chunk_size) {}

uint64_t Compressor::Offset(uint64_t k) const {
  return plan_.first_chunk(k) * chunk_size_;
}

size_t Compressor::Bytes(uint64_t k) const {
  const uint64_t full = uint64_t{plan_.chunk_count(k)} * chunk_size_;
  return static_cast<size_t>(std::min(full, file_size_ - Offset(k)));
}

std::string Compressor::Load(uint64_t k, Buffer* raw) const {
  raw->Reserve(Bytes(k));
  return input_.ReadAt(Offset(k), Bytes(k), raw->data());
}

std::string Compressor::Convert(uint64_t k, const Buffer& raw, char* out,
                                size_t* out_size) const {
  const size_t bytes = Bytes(k);
  *out_size = 0;
  for (size_t at = 0; at < bytes; at += chunk_size_) {
    const size_t size = std::min<size_t>(chunk_size_, bytes - at);
    *out_size += EncodeFrame(raw.data() + at, size, out + *out_size);
  }
  return "";
}

size_t Compressor::max_result() const {
  return plan_.max_chunk_count() * MaxFrameSize(chunk_size_);
}

uint64_t Compressor::ResultLimit(uint64_t k, const Buffer&) const {
  return Bytes(k) +
         uint64_t{plan_.chunk_count(k)} * (kFrameHeaderSize + kChecksumSize);
}

Decompressor::Decompressor(const InputFile& input, const BatchPlan& plan,
                           std::vector<Frame> frames)
    : input_(input), plan_(plan), frames_(std::move(frames)) {}

const Frame* Decompressor::Begin(uint64_t k) const {
  // All earlier batches of this rank are full.
  return frames_.data() + plan_.batches_before(k) * plan_.batch();
}

const Frame* Decompressor::End(uint64_t k) const {
  return Begin(k) + plan_.chunk_count(k);
}

// Places the frame bodies one after another, with a gap of one frame header.
std::string Decompressor::Load(uint64_t k, Buffer* raw) const {
  size_t total = 0;
  for (const Frame* f = Begin(k); f != End(k); ++f) {
    total += f->size + kFrameHeaderSize;
  }
  raw->Reserve(total);
  // Usually nothing lies between the frames, and one read gets all of them.
  char* target = raw->data();
  for (const Frame* first = Begin(k); first != End(k);) {
    const Frame* last = first;
    while (last + 1 != End(k) &&
           last[1].offset == last->offset + last->size + kFrameHeaderSize) {
      ++last;
    }
    const size_t size =
        static_cast<size_t>(last->offset + last->size - first->offset);
    std::string error = input_.ReadAt(first->offset, size, target);
    if (!error.empty()) return error;
    target += size + kFrameHeaderSize;
    first = last + 1;
  }
  return "";
}

std::string Decompressor::Convert(uint64_t k, const Buffer& raw, char* out,
                                  size_t* out_size) const {
  *out_size = 0;
  const char* body = raw.data();
  for (const Frame* f = Begin(k); f != End(k); ++f) {
    size_t size = 0;
    const std::string error = DecodeFrame(static_cast<uint8_t>(f->type), body,
                                          f->size, out + *out_size, &size);
    if (!error.empty()) {
      return error + " in the frame at byte " +
             std::to_string(f->offset - kFrameHeaderSize) + " of '" +
             input_.path() + "'";
    }
    *out_size += size;
    body += f->size + kFrameHeaderSize;
  }
  return "";
}

size_t Decompressor::max_result() const {
  return plan_.max_chunk_count() * kMaxChunkSize;
}

uint64_t Decompressor::ResultLimit(uint64_t k, const Buffer& raw) const {
  uint64_t total = 0;
  const char* body = raw.data();
  for (const Frame* f = Begin(k); f != End(k); ++f) {
    total += DecodedSize(static_cast<uint8_t>(f->type), body, f->size);
    body += f->size + kFrameHeaderSize;
  }
  return total;
}

}  // namespace psnappy

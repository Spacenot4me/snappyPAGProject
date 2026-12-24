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
      chunk_size_(chunk_size),
      raw_(new char[size_t{plan.max_chunk_count()} * chunk_size]) {}

size_t Compressor::max_result() const {
  return plan_.max_chunk_count() * MaxFrameSize(chunk_size_);
}

std::string Compressor::Process(uint64_t k, char* out, size_t* out_size) {
  const uint64_t begin = plan_.first_chunk(k) * chunk_size_;
  const size_t bytes = static_cast<size_t>(std::min<uint64_t>(
      uint64_t{plan_.chunk_count(k)} * chunk_size_, file_size_ - begin));
  std::string error = input_.ReadAt(begin, bytes, raw_.get());
  if (!error.empty()) return error;

  *out_size = 0;
  for (size_t at = 0; at < bytes; at += chunk_size_) {
    const size_t size = std::min<size_t>(chunk_size_, bytes - at);
    *out_size += EncodeFrame(raw_.get() + at, size, out + *out_size);
  }
  return "";
}

Decompressor::Decompressor(const InputFile& input, const BatchPlan& plan,
                           std::vector<Frame> frames)
    : input_(input), plan_(plan), frames_(std::move(frames)) {}

size_t Decompressor::max_result() const {
  return plan_.max_chunk_count() * kMaxChunkSize;
}

// Places the frame bodies one after another in `raw_`.
std::string Decompressor::Read(const Frame* begin, const Frame* end) {
  size_t total = 0;
  for (const Frame* f = begin; f != end; ++f) total += f->size;
  if (raw_.size() < total + kFrameHeaderSize * (end - begin)) {
    raw_.resize(total + kFrameHeaderSize * (end - begin));
  }
  // Usually nothing lies between the frames, and one read gets all of them.
  size_t at = 0;
  while (begin != end) {
    const Frame* last = begin;
    while (last + 1 != end &&
           last[1].offset == last->offset + last->size + kFrameHeaderSize) {
      ++last;
    }
    const size_t size =
        static_cast<size_t>(last->offset + last->size - begin->offset);
    std::string error = input_.ReadAt(begin->offset, size, raw_.data() + at);
    if (!error.empty()) return error;
    at += size + kFrameHeaderSize;
    begin = last + 1;
  }
  return "";
}

std::string Decompressor::Process(uint64_t k, char* out, size_t* out_size) {
  // All earlier batches of this rank are full.
  const Frame* const begin =
      frames_.data() + plan_.batches_before(k) * plan_.batch();
  const Frame* const end = begin + plan_.chunk_count(k);
  std::string error = Read(begin, end);
  if (!error.empty()) return error;

  *out_size = 0;
  const char* body = raw_.data();
  for (const Frame* f = begin; f != end; ++f) {
    size_t size = 0;
    error = DecodeFrame(static_cast<uint8_t>(f->type), body, f->size,
                        out + *out_size, &size);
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

}  // namespace psnappy

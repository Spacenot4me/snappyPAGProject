// Compresses or decompresses one file with MPI.
//
//   mpirun -n P psnappy compress   INPUT OUTPUT [--batch CHUNKS]
//   mpirun -n P psnappy decompress INPUT OUTPUT [--batch CHUNKS]
//
// The file is split into independent 64 KiB chunks, and each rank gets one
// consecutive range of chunks. Every rank, rank 0 included, reads its own range
// directly from the input file and runs Snappy on it. Finished chunks travel to
// rank 0 in batches. Rank 0 writes them in chunk order and holds any batch that
// arrives early.

#include <mpi.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <list>
#include <map>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "framing.h"

namespace fs = std::filesystem;

namespace {

constexpr int kBatchTag = 1;
constexpr int kDefaultBatch = 16;  // 1 MiB of input per message.
constexpr int kMaxBatch = 4096;    // Keeps a message far below MPI's int limit.

int g_rank = 0;
int g_size = 1;

// Prints the reason and stops every rank.
[[noreturn]] void Fail(const std::string& message) {
  std::fprintf(stderr, "psnappy (rank %d): %s\n", g_rank, message.c_str());
  std::fflush(stderr);
  MPI_Abort(MPI_COMM_WORLD, 1);
  std::abort();
}

struct Options {
  bool compress = true;
  std::string input;
  std::string output;
  int batch = kDefaultBatch;
};

bool ParseOptions(int argc, char** argv, Options* options) {
  std::vector<std::string> positional;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--batch") {
      if (++i == argc) return false;
      char* end = nullptr;
      const long value = std::strtol(argv[i], &end, 10);
      if (end == argv[i] || *end != '\0' || value < 1 || value > kMaxBatch) {
        return false;
      }
      options->batch = static_cast<int>(value);
    } else {
      positional.push_back(arg);
    }
  }
  if (positional.size() != 3) return false;
  if (positional[0] != "compress" && positional[0] != "decompress") return false;
  options->compress = positional[0] == "compress";
  options->input = positional[1];
  options->output = positional[2];
  return true;
}

// The input file, opened independently by each rank.
class InputFile {
 public:
  explicit InputFile(const std::string& path)
      : path_(path), stream_(path, std::ios::binary) {
    if (!stream_) Fail("cannot open " + path);
  }

  void Read(uint64_t offset, size_t size, char* out) {
    stream_.seekg(static_cast<std::streamoff>(offset));
    stream_.read(out, static_cast<std::streamsize>(size));
    if (!stream_ || static_cast<size_t>(stream_.gcount()) != size) {
      Fail("cannot read " + path_);
    }
  }

 private:
  std::string path_;
  std::ifstream stream_;
};

// Where one chunk sits in the input file. When decompressing, `offset` and
// `size` describe the frame body, which starts after the 4-byte header.
struct Chunk {
  uint64_t offset;
  uint32_t size;
  uint32_t type;  // framing::FrameType; unused when compressing.
};

// A run of consecutive finished chunks. The same bytes form the MPI message.
struct BatchHeader {
  uint64_t first_chunk;
  uint64_t chunk_count;
};

// Time each rank spends per phase, in seconds.
struct Timing {
  double read = 0;
  double codec = 0;
  double comm = 0;   // Rank 0 waiting for and receiving batches.
  double write = 0;  // Rank 0 writing the output file.
};

// First chunk of `rank` when `count` chunks are split into consecutive ranges
// whose sizes differ by at most one.
uint64_t RangeBegin(uint64_t count, int rank) {
  const uint64_t base = count / g_size;
  const uint64_t extra = count % g_size;
  return base * rank + std::min<uint64_t>(rank, extra);
}

// Follows the frame headers of a .sz file to find every data chunk.
std::vector<Chunk> IndexFrames(InputFile* input, uint64_t file_size) {
  using namespace framing;
  std::vector<Chunk> chunks;
  uint64_t position = 0;
  while (position < file_size) {
    const std::string where = " at byte " + std::to_string(position);
    unsigned char header[kFrameHeaderSize];
    if (file_size - position < sizeof(header)) Fail("truncated frame" + where);
    input->Read(position, sizeof(header), reinterpret_cast<char*>(header));
    const uint8_t type = header[0];
    const uint32_t size = header[1] | header[2] << 8 | header[3] << 16;
    const uint64_t body = position + kFrameHeaderSize;
    if (position == 0 && type != kStreamIdentifier) {
      Fail("input is not a Snappy framed (.sz) file");
    }
    if (file_size - body < size) Fail("truncated frame" + where);

    if (type == kStreamIdentifier) {
      char id[kStreamHeaderSize - kFrameHeaderSize];
      if (size != sizeof(id)) Fail("bad stream identifier" + where);
      input->Read(body, sizeof(id), id);
      if (std::memcmp(id, kStreamHeader + kFrameHeaderSize, sizeof(id)) != 0) {
        Fail("bad stream identifier" + where);
      }
    } else if (type == kCompressed || type == kUncompressed) {
      chunks.push_back({body, size, type});
    } else if (type < kFirstSkippable) {
      Fail("unsupported frame type" + where);
    }
    position = body + size;
  }
  if (file_size == 0) Fail("input is empty, not a Snappy framed (.sz) file");
  return chunks;
}

// The chunks of an uncompressed file follow from its size alone.
Chunk PlainChunk(uint64_t file_size, uint64_t id) {
  const uint64_t offset = id * framing::kChunkSize;
  const uint64_t size =
      std::min<uint64_t>(framing::kChunkSize, file_size - offset);
  return {offset, static_cast<uint32_t>(size), 0};
}

// Returns this rank's chunks. Sets `total` to the number of chunks in the file.
std::vector<Chunk> AssignChunks(bool compress, InputFile* input,
                                uint64_t file_size, uint64_t* total) {
  if (compress) {
    *total = (file_size + framing::kChunkSize - 1) / framing::kChunkSize;
    std::vector<Chunk> mine;
    const uint64_t end = RangeBegin(*total, g_rank + 1);
    for (uint64_t id = RangeBegin(*total, g_rank); id < end; ++id) {
      mine.push_back(PlainChunk(file_size, id));
    }
    return mine;
  }

  // Compressed chunks have unequal sizes, so rank 0 locates them for everyone.
  std::vector<Chunk> all;
  if (g_rank == 0) all = IndexFrames(input, file_size);
  *total = all.size();
  MPI_Bcast(total, 1, MPI_UINT64_T, 0, MPI_COMM_WORLD);

  std::vector<int> counts(g_size), offsets(g_size);
  for (int r = 0; r < g_size; ++r) {
    offsets[r] = static_cast<int>(RangeBegin(*total, r));
    counts[r] = static_cast<int>(RangeBegin(*total, r + 1)) - offsets[r];
  }
  MPI_Datatype chunk_type;
  MPI_Type_contiguous(sizeof(Chunk), MPI_BYTE, &chunk_type);
  MPI_Type_commit(&chunk_type);
  std::vector<Chunk> mine(counts[g_rank]);
  MPI_Scatterv(all.data(), counts.data(), offsets.data(), chunk_type,
               mine.data(), counts[g_rank], chunk_type, 0, MPI_COMM_WORLD);
  MPI_Type_free(&chunk_type);
  return mine;
}

// Reads and processes chunks [begin, end) of `mine`. `first_id` is the file-wide
// ID of mine[0]. The result starts with a BatchHeader.
std::vector<char> ProcessBatch(bool compress, InputFile* input,
                               const std::vector<Chunk>& mine, size_t begin,
                               size_t end, uint64_t first_id, Timing* timing) {
  const double start = MPI_Wtime();
  const uint64_t offset = mine[begin].offset;
  const uint64_t bytes = mine[end - 1].offset + mine[end - 1].size - offset;
  std::vector<char> raw(bytes);
  input->Read(offset, raw.size(), raw.data());
  const double loaded = MPI_Wtime();
  timing->read += loaded - start;

  const BatchHeader header = {first_id + begin, end - begin};
  std::vector<char> batch(sizeof(header));
  std::memcpy(batch.data(), &header, sizeof(header));
  batch.reserve(sizeof(header) + (end - begin) * (framing::kChunkSize + 16));
  for (size_t i = begin; i < end; ++i) {
    const char* data = raw.data() + (mine[i].offset - offset);
    if (compress) {
      framing::AppendFrame(data, mine[i].size, &batch);
    } else if (const char* error = framing::AppendDecoded(
                   static_cast<uint8_t>(mine[i].type), data, mine[i].size,
                   &batch)) {
      Fail("chunk " + std::to_string(first_id + i) + ": " + error);
    }
  }
  timing->codec += MPI_Wtime() - loaded;
  return batch;
}

// Rank 0's output side: accepts batches in any order, writes in chunk order.
class OrderedWriter {
 public:
  OrderedWriter(const std::string& path, Timing* timing)
      : path_(path), stream_(path, std::ios::binary), timing_(timing) {
    if (!stream_) Fail("cannot create " + path);
  }

  void WriteBytes(const char* data, size_t size) {
    const double start = MPI_Wtime();
    stream_.write(data, static_cast<std::streamsize>(size));
    if (!stream_) Fail("cannot write " + path_);
    written_ += size;
    timing_->write += MPI_Wtime() - start;
  }

  void Add(std::vector<char> batch) {
    BatchHeader header;
    std::memcpy(&header, batch.data(), sizeof(header));
    held_.emplace(header.first_chunk, std::move(batch));
    // Write everything that is now next in line.
    for (auto it = held_.begin();
         it != held_.end() && it->first == next_chunk_; it = held_.erase(it)) {
      std::memcpy(&header, it->second.data(), sizeof(header));
      WriteBytes(it->second.data() + sizeof(header),
                 it->second.size() - sizeof(header));
      next_chunk_ += header.chunk_count;
    }
  }

  void Close() {
    const double start = MPI_Wtime();
    stream_.close();
    if (!stream_) Fail("cannot write " + path_);
    timing_->write += MPI_Wtime() - start;
  }

  uint64_t next_chunk() const { return next_chunk_; }
  uint64_t written() const { return written_; }

 private:
  std::string path_;
  std::ofstream stream_;
  Timing* timing_;
  std::map<uint64_t, std::vector<char>> held_;  // Keyed by first chunk ID.
  uint64_t next_chunk_ = 0;
  uint64_t written_ = 0;
};

void ReceiveBatch(const MPI_Status& status, OrderedWriter* writer,
                  Timing* timing) {
  const double start = MPI_Wtime();
  int size = 0;
  MPI_Get_count(&status, MPI_BYTE, &size);
  std::vector<char> batch(size);
  MPI_Recv(batch.data(), size, MPI_BYTE, status.MPI_SOURCE, kBatchTag,
           MPI_COMM_WORLD, MPI_STATUS_IGNORE);
  timing->comm += MPI_Wtime() - start;
  writer->Add(std::move(batch));
}

// Sends that MPI has not finished yet; their buffers must stay alive.
class PendingSends {
 public:
  void Send(std::vector<char> batch) {
    sends_.push_back({std::move(batch), MPI_REQUEST_NULL});
    Pending& p = sends_.back();
    MPI_Isend(p.batch.data(), static_cast<int>(p.batch.size()), MPI_BYTE, 0,
              kBatchTag, MPI_COMM_WORLD, &p.request);
  }

  // Frees completed sends. Calling it often also lets MPI make progress.
  void Collect() {
    for (auto it = sends_.begin(); it != sends_.end();) {
      int done = 0;
      MPI_Test(&it->request, &done, MPI_STATUS_IGNORE);
      it = done ? sends_.erase(it) : std::next(it);
    }
  }

  void WaitAll() {
    for (Pending& p : sends_) MPI_Wait(&p.request, MPI_STATUS_IGNORE);
    sends_.clear();
  }

 private:
  struct Pending {
    std::vector<char> batch;
    MPI_Request request;
  };
  std::list<Pending> sends_;
};

void Run(const Options& options) {
  uint64_t file_size = 0;
  if (g_rank == 0) {
    std::error_code error;
    file_size = fs::file_size(options.input, error);
    if (error) Fail("cannot open " + options.input + ": " + error.message());
    if (fs::equivalent(options.input, options.output, error)) {
      Fail("input and output are the same file");
    }
  }
  // Write to a temporary name so that a failed run never leaves a file that
  // looks finished.
  const std::string partial = options.output + ".part";

  MPI_Barrier(MPI_COMM_WORLD);
  const double start = MPI_Wtime();
  Timing timing;
  MPI_Bcast(&file_size, 1, MPI_UINT64_T, 0, MPI_COMM_WORLD);
  InputFile input(options.input);
  uint64_t total = 0;
  const std::vector<Chunk> mine =
      AssignChunks(options.compress, &input, file_size, &total);
  const uint64_t first_id = RangeBegin(total, g_rank);
  const size_t step = static_cast<size_t>(options.batch);
  uint64_t output_size = 0;

  if (g_rank == 0) {
    OrderedWriter writer(partial, &timing);
    if (options.compress) {
      writer.WriteBytes(framing::kStreamHeader, framing::kStreamHeaderSize);
    }
    for (size_t i = 0; i < mine.size(); i += step) {
      writer.Add(ProcessBatch(options.compress, &input, mine, i,
                              std::min(i + step, mine.size()), first_id,
                              &timing));
      // Take in what has arrived, so that the other ranks are not held up
      // while rank 0 works on its own share.
      for (;;) {
        int ready = 0;
        MPI_Status status;
        MPI_Iprobe(MPI_ANY_SOURCE, kBatchTag, MPI_COMM_WORLD, &ready, &status);
        if (!ready) break;
        ReceiveBatch(status, &writer, &timing);
      }
    }
    while (writer.next_chunk() < total) {
      const double before = MPI_Wtime();
      MPI_Status status;
      MPI_Probe(MPI_ANY_SOURCE, kBatchTag, MPI_COMM_WORLD, &status);
      timing.comm += MPI_Wtime() - before;
      ReceiveBatch(status, &writer, &timing);
    }
    writer.Close();
    output_size = writer.written();
  } else {
    PendingSends sends;
    for (size_t i = 0; i < mine.size(); i += step) {
      sends.Send(ProcessBatch(options.compress, &input, mine, i,
                              std::min(i + step, mine.size()), first_id,
                              &timing));
      sends.Collect();
    }
    sends.WaitAll();
  }
  const double elapsed = MPI_Wtime() - start;

  double local[2] = {timing.read, timing.codec};
  double slowest[2] = {0, 0};
  MPI_Reduce(local, slowest, 2, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);

  if (g_rank == 0) {
    std::error_code error;
    fs::rename(partial, options.output, error);
    if (error) Fail("cannot create " + options.output + ": " + error.message());
    std::printf(
        "op=%s ranks=%d batch=%d chunks=%llu in_bytes=%llu out_bytes=%llu "
        "elapsed_s=%.6f max_read_s=%.6f max_codec_s=%.6f rank0_comm_s=%.6f "
        "rank0_write_s=%.6f\n",
        options.compress ? "compress" : "decompress", g_size, options.batch,
        static_cast<unsigned long long>(total),
        static_cast<unsigned long long>(file_size),
        static_cast<unsigned long long>(output_size), elapsed, slowest[0],
        slowest[1], timing.comm, timing.write);
  }
}

}  // namespace

int main(int argc, char** argv) {
  MPI_Init(&argc, &argv);
  MPI_Comm_rank(MPI_COMM_WORLD, &g_rank);
  MPI_Comm_size(MPI_COMM_WORLD, &g_size);
  Options options;
  const bool valid = ParseOptions(argc, argv, &options);
  if (valid) {
    Run(options);
  } else if (g_rank == 0) {
    std::fprintf(stderr,
                 "Usage: mpirun -n P psnappy compress|decompress INPUT OUTPUT "
                 "[--batch CHUNKS]\n"
                 "  --batch  64 KiB chunks per MPI message, 1-%d (default %d)\n",
                 kMaxBatch, kDefaultBatch);
  }
  MPI_Finalize();
  return valid ? 0 : 2;
}

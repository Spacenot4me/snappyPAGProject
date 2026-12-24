// Compresses or decompresses one file with several MPI processes. See specs.md,
// section 5.
//
// Ranks take batches of chunks in turns. Each rank reads its own batches from
// the input. Rank 0 receives the finished batches in order and writes them.

#include <mpi.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "batch_plan.h"
#include "batch_source.h"
#include "batch_worker.h"
#include "buffer.h"
#include "file_io.h"
#include "frame_index.h"
#include "framing.h"
#include "options.h"
#include "ordered_output.h"

namespace psnappy {
namespace {

constexpr int kBatchTag = 1;
constexpr int kErrorTag = 2;
constexpr int kFramesTag = 3;
constexpr int kDoneTag = 4;  // A rank has sent its last message.
constexpr int kStopTag = 5;  // Rank 0 needs no more batches.

// Rank 0's part of the result line.
struct Report {
  uint64_t chunks = 0;
  uint64_t in_bytes = 0;
  uint64_t out_bytes = 0;
  double elapsed = 0;
  double index = 0;
  double comm = 0;
  double write = 0;
};

bool StopRequested() {
  int ready = 0;
  MPI_Iprobe(0, kStopTag, MPI_COMM_WORLD, &ready, MPI_STATUS_IGNORE);
  return ready != 0;
}

// Ranks other than 0: process own batches and send them to rank 0.
void SendBatches(const BatchPlan& plan, size_t max_result, int rank,
                 BatchSource* source) {
  // Two buffers: one travels while the next is filled. Synchronous sends finish
  // only when rank 0 receives, so even small messages cannot pile up there.
  Buffer buffers[2];
  std::string error = CatchNoMemory([&] {
    for (Buffer& buffer : buffers) buffer.Reserve(max_result);
    return "";
  });
  MPI_Request requests[2] = {MPI_REQUEST_NULL, MPI_REQUEST_NULL};
  int slot = 0;
  for (uint64_t k = static_cast<uint64_t>(rank);
       error.empty() && k < plan.batch_count() && !StopRequested();
       k += static_cast<uint64_t>(plan.ranks())) {
    MPI_Wait(&requests[slot], MPI_STATUS_IGNORE);
    size_t size = 0;
    error = source->Process(k, buffers[slot].data(), &size);
    if (!error.empty()) break;
    MPI_Issend(buffers[slot].data(), static_cast<int>(size), MPI_CHAR, 0,
               kBatchTag, MPI_COMM_WORLD, &requests[slot]);
    slot = 1 - slot;
  }
  if (!error.empty()) {
    MPI_Send(error.data(), static_cast<int>(error.size()), MPI_CHAR, 0,
             kErrorTag, MPI_COMM_WORLD);
  }
  MPI_Waitall(2, requests, MPI_STATUSES_IGNORE);
  MPI_Send(nullptr, 0, MPI_CHAR, 0, kDoneTag, MPI_COMM_WORLD);
  MPI_Recv(nullptr, 0, MPI_CHAR, 0, kStopTag, MPI_COMM_WORLD,
           MPI_STATUS_IGNORE);
}

// Receives the next message from `source` and returns its tag. A batch goes to
// `out`, which has room for the largest one.
int Receive(int source, char* out, size_t* out_size, std::string* error) {
  MPI_Status status;
  MPI_Probe(source, MPI_ANY_TAG, MPI_COMM_WORLD, &status);
  int size = 0;
  MPI_Get_count(&status, MPI_CHAR, &size);
  if (status.MPI_TAG == kErrorTag) {
    error->resize(static_cast<size_t>(size));
    out = &(*error)[0];
  }
  MPI_Recv(out, size, MPI_CHAR, source, status.MPI_TAG, MPI_COMM_WORLD,
           MPI_STATUS_IGNORE);
  *out_size = static_cast<size_t>(size);
  return status.MPI_TAG;
}

// Rank 0: ends SendBatches on all other ranks, also in the middle of the work.
// This is cleaner than MPI_Abort, which makes Open MPI print internal messages.
void StopOtherRanks(int ranks, char* scratch) {
  for (int r = 1; r < ranks; ++r) {
    MPI_Send(nullptr, 0, MPI_CHAR, r, kStopTag, MPI_COMM_WORLD);
  }
  for (int r = 1; r < ranks; ++r) {
    size_t size = 0;
    std::string error;
    while (Receive(r, scratch, &size, &error) != kDoneTag) {
    }
  }
}

// Rank 0: puts batch `k` at `out`, from its own work or from another rank.
std::string GetBatch(const BatchPlan& plan, uint64_t k, BatchSource* source,
                     char* out, size_t* out_size, Report* report) {
  if (plan.owner(k) == 0) return source->Process(k, out, out_size);
  const double start = Now();
  std::string error;
  Receive(plan.owner(k), out, out_size, &error);
  report->comm += Now() - start;
  return error;
}

// Rank 0: writes data to a file that is ready to use after Close.
class TimedOutput {
 public:
  explicit TimedOutput(Report* report) : report_(report) {}

  std::string Open(const Options& options, const InputFile& input) {
    return Timed(
        [&] { return file_.Open(options.output, input, options.force); });
  }
  std::string Write(const char* data, size_t size) {
    report_->out_bytes += size;
    return Timed([&] { return file_.Write(data, size); });
  }
  std::string Close() {
    return Timed([&] { return file_.Close(); });
  }
  std::string Finish() { return file_.Finish(); }

 private:
  template <typename Action>
  std::string Timed(Action action) {
    const double start = Now();
    std::string error = action();
    report_->write += Now() - start;
    return error;
  }

  OutputFile file_;
  Report* report_;
};

// Rank 0, file mode: writes every batch as soon as it is there.
std::string WriteBatches(const Options& options, const BatchPlan& plan,
                         BatchSource* source, char* buffer, double start,
                         TimedOutput* output, Report* report) {
  std::string error;
  if (options.compress) {
    error = output->Write(StreamHeader().data(), StreamHeader().size());
  }
  if (error.empty()) {
    error = PutInOrder(
        plan,
        [&](uint64_t k, size_t* size) {
          return GetBatch(plan, k, source, buffer, size, report);
        },
        [&](size_t size) { return output->Write(buffer, size); });
  }
  if (error.empty()) error = output->Close();
  report->elapsed = Now() - start;
  if (error.empty()) error = output->Finish();
  return error;
}

// Rank 0, in-memory mode: collects all batches in `memory` and writes the file
// after the clock has stopped.
std::string CollectBatches(const Options& options, const BatchPlan& plan,
                           BatchSource* source, char* memory, double start,
                           TimedOutput* output, Report* report) {
  size_t total = 0;
  if (options.compress) {
    total = StreamHeader().size();
    std::memcpy(memory, StreamHeader().data(), total);
  }
  std::string error = PutInOrder(
      plan,
      [&](uint64_t k, size_t* size) {
        return GetBatch(plan, k, source, memory + total, size, report);
      },
      [&](size_t size) {
        total += size;
        return std::string();
      });
  report->elapsed = Now() - start;
  if (error.empty()) error = output->Write(memory, total);
  if (error.empty()) error = output->Close();
  if (error.empty()) error = output->Finish();
  report->write = 0;  // Not part of the measured time.
  return error;
}

// Gives every rank the frames of its own batches. `all` is used on rank 0.
std::vector<Frame> DealFrames(const std::vector<Frame>& all,
                              const BatchPlan& plan, int rank) {
  MPI_Datatype type;
  MPI_Type_contiguous(sizeof(Frame), MPI_BYTE, &type);
  MPI_Type_commit(&type);
  std::vector<Frame> mine;
  if (rank != 0) {
    mine.resize(plan.chunks_of_rank(rank));
    MPI_Recv(mine.data(), static_cast<int>(mine.size()), type, 0, kFramesTag,
             MPI_COMM_WORLD, MPI_STATUS_IGNORE);
  }
  for (int r = plan.ranks() - 1; rank == 0 && r >= 0; --r) {
    mine.clear();
    mine.reserve(plan.chunks_of_rank(r));
    for (uint64_t k = static_cast<uint64_t>(r); k < plan.batch_count();
         k += static_cast<uint64_t>(plan.ranks())) {
      const auto begin =
          all.begin() + static_cast<std::ptrdiff_t>(plan.first_chunk(k));
      mine.insert(mine.end(), begin, begin + plan.chunk_count(k));
    }
    if (r > 0) {
      MPI_Send(mine.data(), static_cast<int>(mine.size()), type, r, kFramesTag,
               MPI_COMM_WORLD);
    }
  }
  MPI_Type_free(&type);
  return mine;
}

// Rank 0 finds the frames of a .sz file.
std::string FindFrames(const InputFile& input, std::vector<Frame>* frames) {
  std::string read_error;
  const std::string error = IndexFrames(
      input.size(),
      [&](uint64_t offset, size_t size, char* out) {
        read_error = input.ReadAt(offset, size, out);
        return read_error.empty();
      },
      frames);
  if (!read_error.empty()) return read_error;
  return error.empty() ? "" : "'" + input.path() + "': " + error;
}

// Rank 0 opens both files and finds out how many chunks there are.
std::string Prepare(const Options& options, InputFile* input,
                    TimedOutput* output, std::vector<Frame>* frames,
                    Report* report) {
  std::string error = input->Open(options.input);
  if (error.empty()) error = output->Open(options, *input);
  if (!error.empty()) return error;
  report->in_bytes = input->size();
  report->chunks = ChunkCount(input->size(), options.chunk_size);
  if (!options.compress) {
    const double start = Now();
    error = FindFrames(*input, frames);
    report->index = Now() - start;
    report->chunks = frames->size();
  }
  return error;
}

void PrintReport(const Options& options, int ranks, const Report& report,
                 const double (&slowest)[2]) {
  const uint64_t original =
      options.compress ? report.in_bytes : report.out_bytes;
  std::printf(
      "op=%s ranks=%d batch=%u chunk_kib=%u mode=%s chunks=%llu in_bytes=%llu "
      "out_bytes=%llu elapsed_s=%.6f mib_per_s=%.3f index_s=%.6f "
      "max_read_s=%.6f max_codec_s=%.6f rank0_comm_s=%.6f rank0_write_s=%.6f\n",
      options.compress ? "compress" : "decompress", ranks, options.batch,
      options.compress ? options.chunk_size / 1024 : 0,
      options.in_memory ? "memory" : "file",
      static_cast<unsigned long long>(report.chunks),
      static_cast<unsigned long long>(report.in_bytes),
      static_cast<unsigned long long>(report.out_bytes), report.elapsed,
      static_cast<double>(original) / (1 << 20) / report.elapsed, report.index,
      slowest[0], slowest[1], report.comm, report.write);
}

// Returns what went wrong on rank 0, and an empty string on other ranks.
std::string Run(const Options& options, int rank, int ranks) {
  MPI_Barrier(MPI_COMM_WORLD);
  double start = Now();
  Report report;
  InputFile input;
  TimedOutput output(&report);
  std::vector<Frame> frames;
  std::string error;
  if (rank == 0) {
    error = Prepare(options, &input, &output, &frames, &report);
  } else {
    // If this fails, reading the first batch reports it.
    input.Open(options.input);
  }
  uint64_t shared[3] = {report.in_bytes, report.chunks, error.empty()};
  MPI_Bcast(shared, 3, MPI_UINT64_T, 0, MPI_COMM_WORLD);
  if (!shared[2]) return error;
  const BatchPlan plan(shared[1], options.batch, ranks);

  std::unique_ptr<BatchWorker> worker;
  if (options.compress) {
    worker.reset(new Compressor(input, shared[0], plan, options.chunk_size));
  } else {
    worker.reset(new Decompressor(input, plan, DealFrames(frames, plan, rank)));
    std::vector<Frame>().swap(frames);
  }
  const size_t max_result = worker->max_result();
  BatchSource source(*worker, plan);

  uint64_t memory_size = 0;
  if (options.in_memory) {
    const uint64_t limit = source.Preload(rank);
    MPI_Reduce(&limit, &memory_size, 1, MPI_UINT64_T, MPI_SUM, 0,
               MPI_COMM_WORLD);
    memory_size += StreamHeader().size();
  }

  if (rank == 0) {
    // Converting a batch may use max_result bytes, even near the end.
    Buffer buffer(memory_size + max_result);
    if (options.in_memory) {
      // Makes the system provide the memory now and not while the clock runs.
      std::memset(buffer.data(), 0, memory_size + max_result);
      MPI_Barrier(MPI_COMM_WORLD);
      start = Now();
      error = CollectBatches(options, plan, &source, buffer.data(), start,
                             &output, &report);
    } else {
      error = WriteBatches(options, plan, &source, buffer.data(), start,
                           &output, &report);
    }
    StopOtherRanks(ranks, buffer.data());
  } else {
    if (options.in_memory) MPI_Barrier(MPI_COMM_WORLD);
    SendBatches(plan, max_result, rank, &source);
  }

  const double mine[2] = {source.read_seconds(), source.codec_seconds()};
  double slowest[2] = {0, 0};
  MPI_Reduce(mine, slowest, 2, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
  if (rank == 0 && error.empty()) PrintReport(options, ranks, report, slowest);
  return error;
}

int Main(int argc, char** argv) {
  MPI_Init(&argc, &argv);
  int rank = 0;
  int ranks = 1;
  MPI_Comm_rank(MPI_COMM_WORLD, &rank);
  MPI_Comm_size(MPI_COMM_WORLD, &ranks);

  Options options;
  std::string error =
      ParseOptions(std::vector<std::string>(argv + 1, argv + argc), &options);
  int exit_code = 0;
  if (!error.empty()) {
    error += std::string("\n") + kUsage;
    exit_code = 2;
  } else {
    bool finished = false;
    error = CatchNoMemory([&] {
      std::string problem = Run(options, rank, ranks);
      finished = true;
      return problem;
    });
    if (!finished) {
      // The other ranks may wait for this one for ever. Run has already deleted
      // the temporary file, if this is rank 0.
      std::fprintf(stderr, "psnappy: error: %s\n", error.c_str());
      MPI_Abort(MPI_COMM_WORLD, 1);
    }
    if (!error.empty()) {
      error += "\n";
      exit_code = 1;
    }
  }
  if (rank == 0 && !error.empty()) {
    std::fprintf(stderr, "psnappy: error: %s", error.c_str());
  }
  MPI_Finalize();
  // One failing rank is enough for mpirun, and the others can end normally.
  return rank == 0 ? exit_code : 0;
}

}  // namespace
}  // namespace psnappy

int main(int argc, char** argv) { return psnappy::Main(argc, argv); }

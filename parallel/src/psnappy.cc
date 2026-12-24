// Compresses or decompresses one file with several MPI processes. See specs.md,
// section 5.
//
// Ranks take batches of chunks in turns. Each rank reads its own batches from
// the input. Rank 0 receives the finished batches in order and writes them.

#include <mpi.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "batch_plan.h"
#include "batch_worker.h"
#include "file_io.h"
#include "frame_index.h"
#include "framing.h"
#include "options.h"

namespace psnappy {
namespace {

constexpr int kBatchTag = 1;
constexpr int kErrorTag = 2;
constexpr int kFramesTag = 3;
constexpr int kDoneTag = 4;  // A rank has sent its last message.
constexpr int kStopTag = 5;  // Rank 0 needs no more batches.

struct Buffer {
  explicit Buffer(size_t capacity) : data(new char[capacity]) {}
  std::unique_ptr<char[]> data;
  size_t size = 0;
};

bool StopRequested() {
  int ready = 0;
  MPI_Iprobe(0, kStopTag, MPI_COMM_WORLD, &ready, MPI_STATUS_IGNORE);
  return ready != 0;
}

// Ranks other than 0: process own batches and send them to rank 0.
void SendBatches(const BatchPlan& plan, BatchWorker* worker, int rank,
                 int ranks) {
  // Two buffers: one travels while the next is filled. Synchronous sends finish
  // only when rank 0 receives, so even small messages cannot pile up there.
  Buffer buffers[2] = {Buffer(worker->max_result()),
                       Buffer(worker->max_result())};
  MPI_Request requests[2] = {MPI_REQUEST_NULL, MPI_REQUEST_NULL};
  int slot = 0;
  for (uint64_t k = static_cast<uint64_t>(rank);
       k < plan.batch_count() && !StopRequested();
       k += static_cast<uint64_t>(ranks)) {
    MPI_Wait(&requests[slot], MPI_STATUS_IGNORE);
    Buffer& buffer = buffers[slot];
    const std::string error =
        worker->Process(k, buffer.data.get(), &buffer.size);
    if (!error.empty()) {
      MPI_Send(error.data(), static_cast<int>(error.size()), MPI_CHAR, 0,
               kErrorTag, MPI_COMM_WORLD);
      break;
    }
    MPI_Issend(buffer.data.get(), static_cast<int>(buffer.size), MPI_CHAR, 0,
               kBatchTag, MPI_COMM_WORLD, &requests[slot]);
    slot = 1 - slot;
  }
  MPI_Waitall(2, requests, MPI_STATUSES_IGNORE);
  MPI_Send(nullptr, 0, MPI_CHAR, 0, kDoneTag, MPI_COMM_WORLD);
  MPI_Recv(nullptr, 0, MPI_CHAR, 0, kStopTag, MPI_COMM_WORLD,
           MPI_STATUS_IGNORE);
}

// Receives the next message from `source` and returns its tag.
int Receive(int source, Buffer* buffer, std::string* error) {
  MPI_Status status;
  MPI_Probe(source, MPI_ANY_TAG, MPI_COMM_WORLD, &status);
  int size = 0;
  MPI_Get_count(&status, MPI_CHAR, &size);
  char* target = buffer->data.get();
  if (status.MPI_TAG == kErrorTag) {
    error->resize(static_cast<size_t>(size));
    target = &(*error)[0];
  }
  MPI_Recv(target, size, MPI_CHAR, source, status.MPI_TAG, MPI_COMM_WORLD,
           MPI_STATUS_IGNORE);
  buffer->size = static_cast<size_t>(size);
  return status.MPI_TAG;
}

// Rank 0: ends SendBatches on all other ranks, also in the middle of the work.
// This is cleaner than MPI_Abort, which makes Open MPI print internal messages.
void StopOtherRanks(int ranks, Buffer* buffer) {
  for (int r = 1; r < ranks; ++r) {
    MPI_Send(nullptr, 0, MPI_CHAR, r, kStopTag, MPI_COMM_WORLD);
  }
  for (int r = 1; r < ranks; ++r) {
    int tag = kBatchTag;
    while (tag != kDoneTag) {
      std::string ignored;
      tag = Receive(r, buffer, &ignored);
    }
  }
}

// Rank 0: process own batches, receive the others, write all in order.
std::string WriteBatches(const BatchPlan& plan, BatchWorker* worker,
                         OutputFile* output, Buffer* buffer) {
  for (uint64_t k = 0; k < plan.batch_count(); ++k) {
    std::string error;
    if (plan.owner(k) == 0) {
      error = worker->Process(k, buffer->data.get(), &buffer->size);
    } else {
      Receive(plan.owner(k), buffer, &error);
    }
    if (error.empty()) error = output->Write(buffer->data.get(), buffer->size);
    if (!error.empty()) return error;
  }
  return "";
}

// Rank 0 finds the frames of a .sz file.
std::string FindFrames(const InputFile& input, std::vector<Frame>* frames) {
  const std::string error = IndexFrames(
      input.size(),
      [&input](uint64_t offset, size_t size, char* out) {
        return input.ReadAt(offset, size, out).empty();
      },
      frames);
  return error.empty() ? "" : "'" + input.path() + "': " + error;
}

// Gives every rank the frames of its own batches. `all` is used on rank 0.
std::vector<Frame> DealFrames(const std::vector<Frame>& all,
                              const BatchPlan& plan, int rank, int ranks) {
  MPI_Datatype type;
  MPI_Type_contiguous(sizeof(Frame), MPI_BYTE, &type);
  MPI_Type_commit(&type);
  std::vector<Frame> mine;
  if (rank != 0) {
    mine.resize(plan.chunks_of_rank(rank));
    MPI_Recv(mine.data(), static_cast<int>(mine.size()), type, 0, kFramesTag,
             MPI_COMM_WORLD, MPI_STATUS_IGNORE);
  }
  for (int r = ranks - 1; rank == 0 && r >= 0; --r) {
    mine.clear();
    mine.reserve(plan.chunks_of_rank(r));
    for (uint64_t k = static_cast<uint64_t>(r); k < plan.batch_count();
         k += static_cast<uint64_t>(ranks)) {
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

// What rank 0 knows about the input before the work starts.
struct Input {
  InputFile file;
  uint64_t size = 0;
  uint64_t chunks = 0;
  std::vector<Frame> frames;  // Only on rank 0 when decompressing.
};

std::string OpenInput(const Options& options, Input* input) {
  std::string error = input->file.Open(options.input);
  if (!error.empty()) return error;
  input->size = input->file.size();
  input->chunks = ChunkCount(input->size, options.chunk_size);
  if (!options.compress) {
    error = FindFrames(input->file, &input->frames);
    input->chunks = input->frames.size();
  }
  return error;
}

std::string WriteOutput(const Options& options, const InputFile& input,
                        const BatchPlan& plan, BatchWorker* worker,
                        Buffer* buffer) {
  OutputFile output;
  std::string error = output.Open(options.output, input, options.force);
  if (error.empty() && options.compress) {
    error = output.Write(StreamHeader().data(), StreamHeader().size());
  }
  if (error.empty()) error = WriteBatches(plan, worker, &output, buffer);
  if (error.empty()) error = output.Close();
  if (error.empty()) error = output.Finish();
  return error;
}

// Returns what went wrong on rank 0, and an empty string on other ranks.
std::string Run(const Options& options, int rank, int ranks) {
  Input input;
  std::string error;
  if (rank == 0) {
    error = OpenInput(options, &input);
  } else {
    // If this fails, reading the first batch reports it.
    input.file.Open(options.input);
  }
  uint64_t sizes[3] = {input.size, input.chunks, error.empty()};
  MPI_Bcast(sizes, 3, MPI_UINT64_T, 0, MPI_COMM_WORLD);
  if (!sizes[2]) return error;
  const BatchPlan plan(sizes[1], options.batch, ranks);

  std::unique_ptr<BatchWorker> worker;
  if (options.compress) {
    worker.reset(
        new Compressor(input.file, sizes[0], plan, options.chunk_size));
  } else {
    worker.reset(new Decompressor(input.file, plan,
                                  DealFrames(input.frames, plan, rank, ranks)));
    std::vector<Frame>().swap(input.frames);
  }

  if (rank == 0) {
    Buffer buffer(worker->max_result());
    error = WriteOutput(options, input.file, plan, worker.get(), &buffer);
    StopOtherRanks(ranks, &buffer);
  } else {
    SendBatches(plan, worker.get(), rank, ranks);
  }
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
    error = Run(options, rank, ranks);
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

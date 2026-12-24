// Compresses or decompresses one file with several MPI processes. See specs.md,
// section 5.
//
// Ranks take batches of chunks in turns. Each rank reads its own batches from
// the input. Rank 0 receives the finished batches in order and writes them.

#include <mpi.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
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

// Prints the reason and ends every rank, including ranks that wait in MPI
// calls.
[[noreturn]] void Fail(const std::string& error) {
  std::fprintf(stderr, "psnappy: error: %s\n", error.c_str());
  std::fflush(stderr);
  MPI_Abort(MPI_COMM_WORLD, 1);
  std::abort();
}

void FailOnError(const std::string& error) {
  if (!error.empty()) Fail(error);
}

struct Buffer {
  explicit Buffer(size_t capacity) : data(new char[capacity]) {}
  std::unique_ptr<char[]> data;
  size_t size = 0;
};

// Ranks other than 0: process own batches and send them to rank 0.
void SendBatches(const BatchPlan& plan, BatchWorker* worker, int rank,
                 int ranks) {
  // Two buffers: one travels while the next is filled. Synchronous sends finish
  // only when rank 0 receives, so even small messages cannot pile up there.
  Buffer buffers[2] = {Buffer(worker->max_result()),
                       Buffer(worker->max_result())};
  MPI_Request requests[2] = {MPI_REQUEST_NULL, MPI_REQUEST_NULL};
  int slot = 0;
  for (uint64_t k = static_cast<uint64_t>(rank); k < plan.batch_count();
       k += static_cast<uint64_t>(ranks)) {
    MPI_Wait(&requests[slot], MPI_STATUS_IGNORE);
    Buffer& buffer = buffers[slot];
    const std::string error =
        worker->Process(k, buffer.data.get(), &buffer.size);
    if (!error.empty()) {
      // Rank 0 reports the error and ends all ranks, this one included.
      MPI_Ssend(error.data(), static_cast<int>(error.size()), MPI_CHAR, 0,
                kErrorTag, MPI_COMM_WORLD);
      break;
    }
    MPI_Issend(buffer.data.get(), static_cast<int>(buffer.size), MPI_CHAR, 0,
               kBatchTag, MPI_COMM_WORLD, &requests[slot]);
    slot = 1 - slot;
  }
  MPI_Waitall(2, requests, MPI_STATUSES_IGNORE);
}

void ReceiveBatch(int source, Buffer* buffer) {
  MPI_Status status;
  MPI_Probe(source, MPI_ANY_TAG, MPI_COMM_WORLD, &status);
  int size = 0;
  MPI_Get_count(&status, MPI_CHAR, &size);
  if (status.MPI_TAG == kErrorTag) {
    std::string error(static_cast<size_t>(size), '\0');
    MPI_Recv(&error[0], size, MPI_CHAR, source, kErrorTag, MPI_COMM_WORLD,
             MPI_STATUS_IGNORE);
    Fail(error);
  }
  MPI_Recv(buffer->data.get(), size, MPI_CHAR, source, kBatchTag,
           MPI_COMM_WORLD, MPI_STATUS_IGNORE);
  buffer->size = static_cast<size_t>(size);
}

// Rank 0: process own batches, receive the others, write all in order.
void WriteBatches(const BatchPlan& plan, BatchWorker* worker,
                  OutputFile* output) {
  Buffer buffer(worker->max_result());
  for (uint64_t k = 0; k < plan.batch_count(); ++k) {
    if (plan.owner(k) == 0) {
      FailOnError(worker->Process(k, buffer.data.get(), &buffer.size));
    } else {
      ReceiveBatch(plan.owner(k), &buffer);
    }
    FailOnError(output->Write(buffer.data.get(), buffer.size));
  }
}

// Rank 0 finds the frames of a .sz file.
std::vector<Frame> FindFrames(const InputFile& input) {
  std::vector<Frame> frames;
  const std::string error = IndexFrames(
      input.size(),
      [&input](uint64_t offset, size_t size, char* out) {
        return input.ReadAt(offset, size, out).empty();
      },
      &frames);
  if (!error.empty()) Fail("'" + input.path() + "': " + error);
  return frames;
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

void Run(const Options& options, int rank, int ranks) {
  InputFile input;
  FailOnError(input.Open(options.input));

  uint64_t chunks = ChunkCount(input.size(), options.chunk_size);
  std::vector<Frame> frames;
  if (!options.compress && rank == 0) {
    frames = FindFrames(input);
    chunks = frames.size();
  }
  MPI_Bcast(&chunks, 1, MPI_UINT64_T, 0, MPI_COMM_WORLD);
  const BatchPlan plan(chunks, options.batch, ranks);

  std::unique_ptr<BatchWorker> worker;
  if (options.compress) {
    worker.reset(new Compressor(input, plan, options.chunk_size));
  } else {
    worker.reset(
        new Decompressor(input, plan, DealFrames(frames, plan, rank, ranks)));
    std::vector<Frame>().swap(frames);
  }

  if (rank != 0) {
    SendBatches(plan, worker.get(), rank, ranks);
    return;
  }
  OutputFile output;
  FailOnError(output.Open(options.output));
  if (options.compress) {
    FailOnError(output.Write(StreamHeader().data(), StreamHeader().size()));
  }
  WriteBatches(plan, worker.get(), &output);
  FailOnError(output.Close());
}

int Main(int argc, char** argv) {
  MPI_Init(&argc, &argv);
  int rank = 0;
  int ranks = 1;
  MPI_Comm_rank(MPI_COMM_WORLD, &rank);
  MPI_Comm_size(MPI_COMM_WORLD, &ranks);

  Options options;
  const std::string error =
      ParseOptions(std::vector<std::string>(argv + 1, argv + argc), &options);
  if (!error.empty()) {
    if (rank == 0) {
      std::fprintf(stderr, "psnappy: error: %s\n%s", error.c_str(), kUsage);
    }
    MPI_Finalize();
    return 2;
  }
  Run(options, rank, ranks);
  MPI_Finalize();
  return 0;
}

}  // namespace
}  // namespace psnappy

int main(int argc, char** argv) { return psnappy::Main(argc, argv); }

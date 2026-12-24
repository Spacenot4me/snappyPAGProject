// Compresses one file with several MPI processes. See specs.md, section 5.
//
// Ranks take batches of chunks in turns. Each rank reads its own batches from
// the input. Rank 0 receives the finished batches in order and writes them.

#include <mpi.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "batch_plan.h"
#include "file_io.h"
#include "framing.h"
#include "options.h"

namespace psnappy {
namespace {

constexpr int kBatchTag = 1;
constexpr int kErrorTag = 2;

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

// One finished batch, or the reason why it could not be finished.
struct Result {
  std::unique_ptr<char[]> data;
  size_t size = 0;
  std::string error;
};

// Turns batches of the input file into batches of the output file.
class BatchWorker {
 public:
  BatchWorker(const Options& options, const BatchPlan& plan,
              const InputFile& input)
      : options_(options),
        plan_(plan),
        input_(input),
        max_chunks_(plan.batch_count() == 0 ? 0 : plan.chunk_count(0)),
        raw_(new char[max_chunks_ * options.chunk_size]) {}

  // Room for the largest result.
  size_t max_result() const {
    return max_chunks_ * MaxFrameSize(options_.chunk_size);
  }

  void Process(uint64_t k, Result* result) const {
    const uint64_t begin = plan_.first_chunk(k) * options_.chunk_size;
    const size_t bytes = static_cast<size_t>(
        std::min<uint64_t>(uint64_t{plan_.chunk_count(k)} * options_.chunk_size,
                           input_.size() - begin));
    result->size = 0;
    result->error = input_.ReadAt(begin, bytes, raw_.get());
    if (!result->error.empty()) return;
    for (size_t at = 0; at < bytes; at += options_.chunk_size) {
      result->size += EncodeFrame(
          raw_.get() + at, std::min<size_t>(options_.chunk_size, bytes - at),
          result->data.get() + result->size);
    }
  }

 private:
  const Options& options_;
  const BatchPlan& plan_;
  const InputFile& input_;
  size_t max_chunks_;
  std::unique_ptr<char[]> raw_;
};

// Ranks other than 0: process own batches and send them to rank 0.
void SendBatches(const BatchPlan& plan, const BatchWorker& worker, int rank,
                 int ranks) {
  // Two buffers: one travels while the next is filled. Synchronous sends finish
  // only when rank 0 receives, so even small messages cannot pile up there.
  Result results[2];
  MPI_Request requests[2] = {MPI_REQUEST_NULL, MPI_REQUEST_NULL};
  for (Result& r : results) r.data.reset(new char[worker.max_result()]);
  int slot = 0;
  for (uint64_t k = static_cast<uint64_t>(rank); k < plan.batch_count();
       k += static_cast<uint64_t>(ranks)) {
    MPI_Wait(&requests[slot], MPI_STATUS_IGNORE);
    Result& r = results[slot];
    worker.Process(k, &r);
    if (!r.error.empty()) {
      // Rank 0 reports the error and ends all ranks, this one included.
      MPI_Ssend(r.error.data(), static_cast<int>(r.error.size()), MPI_CHAR, 0,
                kErrorTag, MPI_COMM_WORLD);
      break;
    }
    MPI_Issend(r.data.get(), static_cast<int>(r.size), MPI_CHAR, 0, kBatchTag,
               MPI_COMM_WORLD, &requests[slot]);
    slot = 1 - slot;
  }
  MPI_Waitall(2, requests, MPI_STATUSES_IGNORE);
}

void ReceiveBatch(int source, Result* result) {
  MPI_Status status;
  MPI_Probe(source, MPI_ANY_TAG, MPI_COMM_WORLD, &status);
  int size = 0;
  MPI_Get_count(&status, MPI_CHAR, &size);
  if (status.MPI_TAG == kErrorTag) {
    result->error.resize(static_cast<size_t>(size));
    MPI_Recv(&result->error[0], size, MPI_CHAR, source, kErrorTag,
             MPI_COMM_WORLD, MPI_STATUS_IGNORE);
    return;
  }
  MPI_Recv(result->data.get(), size, MPI_CHAR, source, kBatchTag,
           MPI_COMM_WORLD, MPI_STATUS_IGNORE);
  result->size = static_cast<size_t>(size);
}

// Rank 0: process own batches, receive the others, write all in order.
void WriteBatches(const BatchPlan& plan, const BatchWorker& worker,
                  OutputFile* output) {
  Result result;
  result.data.reset(new char[worker.max_result()]);
  for (uint64_t k = 0; k < plan.batch_count(); ++k) {
    if (plan.owner(k) == 0) {
      worker.Process(k, &result);
    } else {
      ReceiveBatch(plan.owner(k), &result);
    }
    FailOnError(result.error);
    FailOnError(output->Write(result.data.get(), result.size));
  }
}

void Run(const Options& options, int rank, int ranks) {
  InputFile input;
  FailOnError(input.Open(options.input));
  uint64_t size = input.size();
  MPI_Bcast(&size, 1, MPI_UINT64_T, 0, MPI_COMM_WORLD);
  if (size != input.size()) Fail("ranks see different input files");

  const BatchPlan plan(ChunkCount(size, options.chunk_size), options.batch,
                       ranks);
  const BatchWorker worker(options, plan, input);
  if (rank == 0) {
    OutputFile output;
    FailOnError(output.Open(options.output));
    FailOnError(output.Write(StreamHeader().data(), StreamHeader().size()));
    WriteBatches(plan, worker, &output);
    FailOnError(output.Close());
  } else {
    SendBatches(plan, worker, rank, ranks);
  }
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

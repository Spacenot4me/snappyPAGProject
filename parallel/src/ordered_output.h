// The order in which rank 0 writes the output. See specs.md, section 5.4.
#ifndef PSNAPPY_ORDERED_OUTPUT_H_
#define PSNAPPY_ORDERED_OUTPUT_H_

#include <cstddef>
#include <cstdint>
#include <string>

#include "batch_plan.h"

namespace psnappy {

// Calls get(k, &size) and then put(size) for every batch, whatever rank it
// comes from. Both return what went wrong or an empty string, and an error ends
// it.
template <typename Get, typename Put>
std::string PutInOrder(const BatchPlan& plan, Get get, Put put) {
  std::string error;
  for (uint64_t k = 0; error.empty() && k < plan.batch_count(); ++k) {
    size_t size = 0;
    error = get(k, &size);
    if (error.empty()) error = put(size);
  }
  return error;
}

}  // namespace psnappy

#endif  // PSNAPPY_ORDERED_OUTPUT_H_

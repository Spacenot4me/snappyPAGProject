// Creates input files for the round trip check.
//
//   make_test_data mixed  SIZE OUTPUT        compressible and random blocks
//   make_test_data random SIZE OUTPUT        incompressible bytes
//   make_test_data flip   OFFSET INPUT OUTPUT   copy with one byte changed
//   make_test_data cut    SIZE   INPUT OUTPUT   copy of the first SIZE bytes

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <random>
#include <string>

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  const bool generate = mode == "mixed" || mode == "random";
  if (!(generate && argc == 4) &&
      !((mode == "flip" || mode == "cut") && argc == 5)) {
    std::fprintf(stderr, "See the top of make_test_data.cc for usage.\n");
    return 2;
  }
  const size_t number = std::strtoull(argv[2], nullptr, 10);
  std::string data;
  if (generate) {
    std::mt19937 rng(12345);  // Fixed seed: the same file every time.
    while (data.size() < number) {
      if (mode == "random" || (data.size() / 100000) % 3 == 2) {
        data.push_back(static_cast<char>(rng() & 0xff));
      } else {
        data += "record " + std::to_string(rng() % 5000) + " status=ok\n";
      }
    }
    data.resize(number);
  } else {
    std::ifstream in(argv[3], std::ios::binary);
    data.assign(std::istreambuf_iterator<char>(in), {});
    if (number >= data.size()) return 1;
    if (mode == "flip") data[number] ^= 0x55;
    if (mode == "cut") data.resize(number);
  }
  std::ofstream out(argv[argc - 1], std::ios::binary);
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
  out.close();
  return out ? 0 : 1;
}

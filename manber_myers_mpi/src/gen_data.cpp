// SPDX-License-Identifier: Apache-2.0
// Simple deterministic dataset generator: writes N MiB of A..Z bytes.
// Usage: ./gen_data <out_path> <MiB> [seed]
#include <cstdint>
#include <cstdlib>
#include <vector>
#include <random>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
    // Basic CLI check
    if (argc < 3) {
        std::cerr << "Usage: " << argv[0] << " <out_path> <MiB> [seed]\n";
        return 1;
    }
    const char* out_path = argv[1];
    uint64_t mib   = std::strtoull(argv[2], nullptr, 10);
    uint64_t seed  = (argc >= 4) ? std::strtoull(argv[3], nullptr, 10) : 42ull;

    // Convert MiB to bytes
    uint64_t bytes = mib * 1024ull * 1024ull;

    // Deterministic PRNG over 0..25 -> map to 'A'..'Z'
    std::mt19937_64 rng(seed);
    std::uniform_int_distribution<int> dist(0, 25);

    // Open output file (make sure the parent dir exists, e.g., 'mkdir -p data')
    std::ofstream out(out_path, std::ios::binary);
    if (!out) {
        std::cerr << "Error: cannot open " << out_path << " for writing\n";
        return 2;
    }

    // Chunked write to keep memory usage low
    std::vector<char> buf(1 << 20); // 1 MiB buffer
    uint64_t remaining = bytes;
    while (remaining > 0) {
        size_t chunk = static_cast<size_t>(std::min<uint64_t>(remaining, buf.size()));
        for (size_t i = 0; i < chunk; ++i) buf[i] = static_cast<char>('A' + dist(rng));
        out.write(buf.data(), chunk);
        remaining -= chunk;
    }
    out.close();
    std::cerr << "Wrote " << bytes << " bytes to " << out_path << " (seed=" << seed << ")\n";
    return 0;
}

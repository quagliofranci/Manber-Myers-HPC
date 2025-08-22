// SPDX-License-Identifier: Apache-2.0
// Parallel Manber–Myers (h-doubling) with MPI — v0 (centralized sort)

#include <mpi.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

struct Key {
    uint32_t r0;   // rank[i]
    uint32_t r1;   // rank[i+h]
    uint32_t idx;  // i
};

// Read whole binary file into 'out'
static bool read_all_bytes(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return false;
    std::streamsize sz = in.tellg();
    if (sz < 0) return false;
    out.resize(static_cast<size_t>(sz));
    in.seekg(0, std::ios::beg);
    in.read(reinterpret_cast<char*>(out.data()), out.size());
    return static_cast<bool>(in);
}

// Rank 0 reads (file if provided, else a single line from stdin). Then broadcast to all.
static std::vector<uint8_t> read_input_allranks(int argc, char** argv, int me) {
    std::vector<uint8_t> text;
    if (me == 0) {
        if (argc >= 2) {
            std::string path = argv[1];
            if (!read_all_bytes(path, text)) {
                std::cerr << "Error: cannot open file '" << path << "'\n";
                std::exit(2);
            }
        } else {
            std::string line;
            std::getline(std::cin, line);
            text.assign(line.begin(), line.end());
        }
    }
    uint64_t n64 = me==0 ? (uint64_t)text.size() : 0ull;
    MPI_Bcast(&n64, 1, MPI_UINT64_T, 0, MPI_COMM_WORLD);
    if (me != 0) text.resize((size_t)n64);
    if (n64) MPI_Bcast(text.data(), (int)n64, MPI_BYTE, 0, MPI_COMM_WORLD);
    return text;
}

int main(int argc, char** argv) {
    MPI_Init(&argc, &argv);
    int me = 0, np = 1;
    MPI_Comm_rank(MPI_COMM_WORLD, &me);
    MPI_Comm_size(MPI_COMM_WORLD, &np);

    // 1) Input
    std::vector<uint8_t> text = read_input_allranks(argc, argv, me);
    const uint32_t n = (uint32_t)text.size();
    if (me == 0) {
        std::cerr << "[info] n=" << n << " bytes, procs=" << np << "\n";
    }

    // 2) ranks[0..n] with sentinel at n (alphabet 1..256, sentinel 0)
    std::vector<uint32_t> ranks(n + 1);
    for (uint32_t i = 0; i < n; ++i) ranks[i] = (uint8_t)text[i] + 1u;
    ranks[n] = 0u;

    // 3) block partition of i in [0..n]
    auto block = [&](int p)->std::pair<uint32_t,uint32_t>{
        uint64_t total = (uint64_t)n + 1ull;
        uint64_t base  = total / np;
        uint64_t rem   = total % np;
        uint64_t start = p * base + (uint64_t)std::min<int>(p, rem);
        uint64_t len   = base + (p < rem ? 1 : 0);
        return { (uint32_t)start, (uint32_t)(start + len) };
    };
    auto [lo, hi] = block(me);

    // 4) MPI datatype for Key
    MPI_Datatype MPI_KEY;
    {
        int bl[3] = {1,1,1};
        MPI_Aint disp[3], base;
        Key dummy{};
        MPI_Get_address(&dummy, &base);
        MPI_Get_address(&dummy.r0, &disp[0]);
        MPI_Get_address(&dummy.r1, &disp[1]);
        MPI_Get_address(&dummy.idx,&disp[2]);
        for (int i=0;i<3;++i) disp[i] -= base;
        MPI_Datatype types[3] = { MPI_UINT32_T, MPI_UINT32_T, MPI_UINT32_T };
        MPI_Type_create_struct(3, bl, disp, types, &MPI_KEY);
        MPI_Type_commit(&MPI_KEY);
    }

    std::vector<Key> local;
    local.reserve(hi - lo);
    std::vector<int> recvcounts(np), displs(np);
    std::vector<uint32_t> SA_inv; // inverse SA built on rank 0 at the end

    // 5) Manber–Myers rounds (h = 1,2,4,...)
    for (uint32_t h = 1; h <= n; h <<= 1) {
        // (a) local keys
        local.clear();
        local.resize(hi - lo);
        for (uint32_t i = lo; i < hi; ++i) {
            Key k;
            k.r0 = ranks[i];
            k.r1 = (i + h <= n) ? ranks[i + h] : 0u;
            k.idx = i;
            local[i - lo] = k;
        }

        // (b) gather sizes
        int localsz = (int)local.size();
        MPI_Gather(&localsz, 1, MPI_INT, recvcounts.data(), 1, MPI_INT, 0, MPI_COMM_WORLD);

        std::vector<Key> all; // only on rank 0
        if (me == 0) {
            int total = 0;
            for (int p = 0; p < np; ++p) { displs[p] = total; total += recvcounts[p]; }
            all.resize((size_t)total);
        }

        // (c) gatherv keys
        MPI_Gatherv(local.data(), localsz, MPI_KEY,
                    me==0 ? all.data() : nullptr, recvcounts.data(), displs.data(), MPI_KEY,
                    0, MPI_COMM_WORLD);

        // (d) sort + re-ranking on rank 0
        int done = 0;
        if (me == 0) {
            std::sort(all.begin(), all.end(), [](const Key& a, const Key& b){
                if (a.r0 != b.r0) return a.r0 < b.r0;
                if (a.r1 != b.r1) return a.r1 < b.r1;
                return a.idx < b.idx;
            });

            std::vector<uint32_t> new_r(n + 1);
            uint32_t cur = 0;
            new_r[ all[0].idx ] = cur;
            for (size_t t = 1; t < all.size(); ++t) {
                const auto& A = all[t-1];
                const auto& B = all[t];
                bool diff = (A.r0 != B.r0) || (A.r1 != B.r1);
                if (diff) ++cur;
                new_r[ B.idx ] = cur;
            }
            ranks.swap(new_r);

            uint32_t mx = 0;
            for (uint32_t i=0;i<=n;++i) mx = std::max(mx, ranks[i]);
            if (mx == n) {
                SA_inv.assign(n + 1, 0);
                for (uint32_t i=0;i<=n;++i) SA_inv[ ranks[i] ] = i;
                done = 1;
            }
        }

        // (e) broadcast ranks + early-stop flag
        MPI_Bcast(ranks.data(), (int)(n + 1), MPI_UINT32_T, 0, MPI_COMM_WORLD);
        MPI_Bcast(&done, 1, MPI_INT, 0, MPI_COMM_WORLD);
        if (done) break;
    }

    // 6) finalize inverse SA (if not already built)
    if (me == 0 && SA_inv.empty()) {
        SA_inv.assign(n + 1, 0);
        for (uint32_t i=0;i<=n;++i) SA_inv[ ranks[i] ] = i;
    }
    if (me != 0) SA_inv.resize(n + 1);
    MPI_Bcast(SA_inv.data(), (int)(n + 1), MPI_UINT32_T, 0, MPI_COMM_WORLD);

    // Print SA without the sentinel: ranks 1..n map to indices in [0..n-1]
    if (me == 0) {
        for (uint32_t r = 1; r <= n; ++r) {
        std::printf("%u\n", SA_inv[r]);  // SA[r-1] = SA_inv[r]
    }
    }

    MPI_Type_free(&MPI_KEY);
    MPI_Finalize();
    return 0;
}

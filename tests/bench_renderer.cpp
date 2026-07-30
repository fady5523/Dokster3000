// SPDX-License-Identifier: AGPL-3.0-or-later

#include "renderer.hpp"
#include <algorithm>
#include <chrono>
#include <climits>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using us = std::chrono::microseconds;

static std::vector<std::string> read_all_md_files(const fs::path& root) {
    std::vector<std::string> files;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(root, ec);
         !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        if (it->is_regular_file() && it->path().extension() == ".md") {
            std::ifstream f(it->path());
            files.emplace_back((std::istreambuf_iterator<char>(f)),
                                std::istreambuf_iterator<char>());
        }
    }
    return files;
}

static uint64_t hash_string(const std::string& s) {
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}

int main(int argc, char** argv) {
    fs::path root = argc > 1 ? argv[1] : fs::current_path();

    std::cout << "bench_renderer: reading .md files from " << root << "\n";
    auto files = read_all_md_files(root);
    if (files.empty()) {
        std::cerr << "No .md files found\n";
        return 1;
    }
    std::cout << "  found " << files.size() << " files, "
              << (files.size() * 4) << " KB total\n";

    std::cout << "  warming CPU caches...\n";
    uint64_t warmup_hash = 0;
    for (int i = 0; i < 3; ++i) {
        for (const auto& md : files) {
            auto html = dokster::render_markdown(md);
            warmup_hash += hash_string(html);
        }
    }
    std::cout << "  warmup hash: " << warmup_hash << "\n";

    const int rounds = 5;
    struct Round {
        double mean_us;
        double min_us;
        double max_us;
    };
    std::vector<Round> results;

    for (int r = 0; r < rounds; ++r) {
        std::vector<double> elapsed_us;
        elapsed_us.reserve(files.size());

        uint64_t verify_hash = 0;
        for (const auto& md : files) {
            auto start = Clock::now();
            auto html = dokster::render_markdown(md);
            auto end = Clock::now();
            verify_hash += hash_string(html);
            elapsed_us.push_back(
                std::chrono::duration_cast<us>(end - start).count());
        }

        auto [min, max] = std::minmax_element(elapsed_us.begin(), elapsed_us.end());
        double mean = std::accumulate(elapsed_us.begin(), elapsed_us.end(), 0.0)
                      / elapsed_us.size();
        results.push_back({mean, *min, *max});
        std::cout << "  round " << (r + 1) << ": mean=" << mean
                  << " us  min=" << *min << " us  max=" << *max
                  << " us  hash=" << verify_hash << "\n";
    }

    double overall_mean = 0;
    double overall_min = std::numeric_limits<double>::max();
    double overall_max = 0;
    for (const auto& rd : results) {
        overall_mean += rd.mean_us;
        overall_min = std::min(overall_min, rd.min_us);
        overall_max = std::max(overall_max, rd.max_us);
    }
    overall_mean /= results.size();

    std::cout << "\n---\noverall: mean=" << overall_mean
              << " us  min=" << overall_min
              << " us  max=" << overall_max << " us\n";
    std::cout << "total pages rendered: " << (files.size() * rounds) << "\n";

    return 0;
}

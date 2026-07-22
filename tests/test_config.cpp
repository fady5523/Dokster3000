// SPDX-License-Identifier: AGPL-3.0-or-later

#include "../src/config.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

static fs::path tmp_dir() {
    fs::path p = fs::temp_directory_path() /
        ("dokster_test_config_" + std::to_string(::getpid()));
    fs::remove_all(p);
    fs::create_directories(p);
    return p;
}

struct Argv {
    std::vector<std::string> storage;
    std::vector<const char*> ptrs;

    Argv() { storage.reserve(16); ptrs.reserve(16); }

    void push(std::string s) {
        storage.emplace_back(std::move(s));
        ptrs.push_back(storage.back().c_str());
    }
    int argc() const { return static_cast<int>(ptrs.size()); }
    char** argv() { return const_cast<char**>(ptrs.data()); }
};

void test_print_help() {
    std::ostringstream oss;
    dokster::print_help(oss);
    const std::string s = oss.str();
    assert(s.find("Usage: dokster") != std::string::npos);
    assert(s.find("--port") != std::string::npos);
    assert(s.find("--host") != std::string::npos);
    assert(s.find("--whitelist") != std::string::npos);
    assert(s.find(".doksterignore") != std::string::npos);
    assert(s.find(".doksterinclude") != std::string::npos);
    std::cout << "  print_help: OK\n";
}

void test_print_version() {
    std::ostringstream oss;
    dokster::print_version(oss);
    assert(oss.str().find(dokster::kVersion) != std::string::npos);
    std::cout << "  print_version: OK\n";
}

void test_to_lower_and_trim() {
    assert(dokster::to_lower("Hello") == "hello");
    assert(dokster::to_lower("ABC123") == "abc123");
    assert(dokster::trim("  hello  ") == "hello");
    assert(dokster::trim("\t\nhi\r\n") == "hi");
    assert(dokster::trim("") == "");
    assert(dokster::trim("   ") == "");
    std::cout << "  to_lower + trim: OK\n";
}

void test_read_pattern_file() {
    auto tmp = tmp_dir();
    fs::path f = tmp / ".doksterignore";
    {
        std::ofstream of(f);
        of << "# top comment\n";
        of << "\n";
        of << "  pattern1  \n";
        of << "pattern2\n";
        of << "# another comment\n";
        of << "*.tmp\n";
        of << "  \n";
    }
    auto patterns = dokster::read_pattern_file(f);
    assert(patterns.size() == 3);
    assert(patterns[0] == "pattern1");
    assert(patterns[1] == "pattern2");
    assert(patterns[2] == "*.tmp");
    fs::remove_all(tmp);
    std::cout << "  read_pattern_file: OK\n";
}

void test_parse_config_defaults() {
    fs::path root = tmp_dir();
    Argv a;
    a.push("dokster");
    a.push(root.string());
    auto cfg = dokster::parse_config(a.argc(), a.argv());
    assert(cfg.root == fs::weakly_canonical(root));
    assert(cfg.port == 3000);
    assert(cfg.host == "0.0.0.0");
    assert(cfg.watcher == true);
    assert(cfg.mode == dokster::FilterMode::Blacklist);
    assert(cfg.patterns.empty());
    fs::remove_all(root);
    std::cout << "  parse_config defaults: OK\n";
}

void test_parse_config_with_dotignore() {
    auto root = tmp_dir();
    {
        std::ofstream(root / ".doksterignore") << "drafts/\n*.private\n";
    }
    Argv a;
    a.push("dokster");
    a.push(root.string());
    auto cfg = dokster::parse_config(a.argc(), a.argv());
    assert(cfg.mode == dokster::FilterMode::Blacklist);
    bool has_drafts = false, has_private = false;
    for (const auto& p : cfg.patterns) {
        if (p == "drafts/") has_drafts = true;
        if (p == "*.private") has_private = true;
    }
    assert(has_drafts);
    assert(has_private);
    fs::remove_all(root);
    std::cout << "  parse_config .doksterignore: OK\n";
}

void test_parse_config_with_dotinclude() {
    auto root = tmp_dir();
    {
        std::ofstream(root / ".doksterinclude") << "public/\nnotes/**\n";
    }
    Argv a;
    a.push("dokster");
    a.push(root.string());
    auto cfg = dokster::parse_config(a.argc(), a.argv());
    assert(cfg.mode == dokster::FilterMode::Whitelist);
    assert(cfg.patterns.size() == 2);
    assert(cfg.patterns[0] == "public/");
    assert(cfg.patterns[1] == "notes/**");
    fs::remove_all(root);
    std::cout << "  parse_config .doksterinclude: OK\n";
}

void test_parse_config_with_host() {
    fs::path root = tmp_dir();
    {
        Argv a;
        a.push("dokster");
        a.push("--host");
        a.push("127.0.0.1");
        a.push(root.string());
        auto cfg = dokster::parse_config(a.argc(), a.argv());
        assert(cfg.host == "127.0.0.1");
    }
    {
        Argv a;
        a.push("dokster");
        a.push("--host");
        a.push("192.168.1.5");
        a.push("--port");
        a.push("8080");
        a.push(root.string());
        auto cfg = dokster::parse_config(a.argc(), a.argv());
        assert(cfg.host == "192.168.1.5");
        assert(cfg.port == 8080);
    }
    fs::remove_all(root);
    std::cout << "  parse_config --host: OK\n";
}

int main() {
    std::cout << "test_config:\n";
    test_print_help();
    test_print_version();
    test_to_lower_and_trim();
    test_read_pattern_file();
    test_parse_config_defaults();
    test_parse_config_with_dotignore();
    test_parse_config_with_dotinclude();
    test_parse_config_with_host();
    std::cout << "All test_config tests passed!\n";
    return 0;
}

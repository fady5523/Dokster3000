// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
// #include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace dokster {

enum class FilterMode { Blacklist, Whitelist };

struct CompiledPattern {
    std::string pattern;        // trailing '/' stripped
    bool directory_only; // true if original ended with '/'
    bool negated = false;
};

struct CompiledPatterns {
    // Heterogeneous lookup: keyed by std::string, looked up with std::string_view
    // (no allocation in the hot loop). Value is the directory_only flag.
    // The custom hash + equal have is_transparent so the unordered_map
    // enables heterogeneous lookup (the default std::hash does not advertise
    // is_transparent, so lookup with a string_view would otherwise fall back
    // to find(const string&)).
    struct Hash {
        using is_transparent = void;
        template <typename T>
        size_t operator()(const T& sv) const noexcept {
            return std::hash<std::string_view>{}(std::string_view(sv));
        }
    };
    std::unordered_map<std::string, bool, Hash, std::equal_to<>> exact_bare_names;
    std::vector<CompiledPattern> wildcard_bare_names;
    std::vector<CompiledPattern> anchored;
    std::vector<CompiledPattern> ordered;
    bool has_negation = false;
};

struct Config {
    fs::path         root;
    FilterMode       mode = FilterMode::Blacklist;
    std::vector<std::string> patterns;
    std::uint16_t    port = 3000;
    std::string      host = "0.0.0.0";
    bool             watcher = true;
    fs::path         config_file;
    CompiledPatterns compiled;
};

inline constexpr const char* kVersion = "0.2.0";

inline void print_help(std::ostream& os = std::cout) {
    os <<
        "Usage: dokster [options] [root_path]\n"
        "\n"
        "  root_path               Directory to serve (default: current working directory)\n"
        "\n"
        "Options:\n"
        "  -p, --port <n>          Port to listen on (default: 3000)\n"
        "      --host <addr>       Address to bind (default: 0.0.0.0, serves LAN)\n"
        "                          Use 127.0.0.1 to restrict to localhost\n"
        "  -w, --whitelist         Use whitelist mode (default: blacklist)\n"
        "  -c, --config <file>     Override ignore/include file\n"
        "      --no-watch          Disable the inotify watcher\n"
        "  -h, --help              Show this help and exit\n"
        "  -V, --version           Show version and exit\n"
        "\n"
        "Filter files:\n"
        "  In blacklist mode (default), paths matching patterns in <root>/.doksterignore\n"
        "  are hidden.\n"
        "\n"
        "  In whitelist mode, only paths matching patterns in <root>/.doksterinclude are\n"
        "  shown. The file must exist and contain at least one pattern.\n"
        "\n"
        "  Pattern syntax: one pattern per line. '#' starts a comment. '*' matches a\n"
        "  single path component, '?' matches a single character. '!' negates a pattern;\n"
        "  later patterns override earlier ones (e.g. 'build/**\\n!build/readme.md'\n"
        "  hides everything under build/ except readme.md).\n"
        "\n"
        "  Blacklist mode is gitignore-style: a bare name matches at any level\n"
        "  (e.g. 'build' matches 'sub/build'). A pattern containing '/' is\n"
        "  anchored to the root; 'sub/build' matches only 'sub/build', not\n"
        "  'a/sub/build'. A leading '/' anchors the pattern to the content\n"
        "  root (e.g. '/build' matches the root-level 'build' directory and\n"
        "  everything under it, gitignore-style). A trailing '/' marks the\n"
        "  pattern as directory-only: it matches directory entries but not\n"
        "  regular files at that name (e.g. 'build/' matches 'build/' but\n"
        "  not a stray 'build' file).\n"
        "\n"
        "  Whitelist mode is strict and anchored to the root: 'a.md' matches only\n"
        "  'a.md'. To match at any depth, prefix with '**/' (e.g. '**/a.md').\n"
        "  'sub/a.md' matches the literal path.\n";
}

inline void print_version(std::ostream& os = std::cout) {
    os << "dokster " << kVersion << "\n";
}

inline std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

inline std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

inline std::vector<std::string> read_pattern_file(const fs::path& path) {
    std::vector<std::string> out;
    std::ifstream f(path);
    if (!f) return out;
    std::string line;
    while (std::getline(f, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        out.push_back(t);
    }
    return out;
}

// Compile a list of raw patterns into the three-bucket form used by
// is_ignored. Called once in parse_config; tests can call it directly.
//
// Categorization rules:
//   - Strip trailing '/' -> set directory_only, remove the '/'
//   - Strip leading  '/' -> mark was_anchored, remove the '/'
//   - Blacklist only: if was_anchored and the remaining pattern is a
//     simple directory name (no '/', no wildcards), append "/**" so the
//     pattern matches the directory and everything under it
//     (gitignore-canonical: "/build" means "build and everything under it")
//   - Whitelist: pass through unchanged (whitelist is strict-anchored;
//     users wanting "any depth" write "**/foo" explicitly)
//
// Bucket assignment on the stripped pattern:
//   - no '/' and no '*' or '?' -> exact_bare_names[pattern] = directory_only
//   - no '/' and has wildcard   -> wildcard_bare_names
//   - has '/'                   -> anchored
inline CompiledPatterns compile_patterns(const std::vector<std::string>& patterns, FilterMode mode) {
    CompiledPatterns cp;
    std::vector<CompiledPattern> ordered;
    for (const auto& raw : patterns) {
        std::string p = raw;
        bool dir_only = false;
        bool was_anchored = false;
        bool negated = false;

        if (!p.empty() && p.front() == '!'){
            negated = true;
            p.erase(0, 1);
        }

        if (!p.empty() && p.back() == '/') {
            dir_only = true;
            p.pop_back();
        }
        if (!p.empty() && p.front() == '/') {
            was_anchored = true;
            p.erase(0, 1);
        }
        if (p.empty()) continue;

        if (was_anchored && mode == FilterMode::Blacklist) {
            bool has_wildcard = p.find('*') != std::string::npos
                             || p.find('?') != std::string::npos;
            bool has_slash    = p.find('/') != std::string::npos;
            if (!has_wildcard && !has_slash) {
                p += "/**";
            }
        }

        ordered.push_back({p, dir_only, negated});

        if (negated) {
            cp.has_negation = true;
        } else {
            bool has_slash    = p.find('/') != std::string::npos;
            bool has_wildcard = p.find('*') != std::string::npos
                             || p.find('?') != std::string::npos;
            if (!has_slash) {
                if (!has_wildcard) {
                    cp.exact_bare_names.emplace(p, dir_only);
                } else {
                    cp.wildcard_bare_names.push_back({p, dir_only, false});
                }
            } else {
                cp.anchored.push_back({p, dir_only, false});
            }
        }
    }
    if (cp.has_negation) {
        cp.ordered = std::move(ordered);
    }
    return cp;
}

inline Config parse_config(int argc, char** argv) {
    Config cfg;
    fs::path config_override;
    bool whitelist_flag = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            print_help();
            std::exit(0);
        }
        if (arg == "-V" || arg == "--version") {
            print_version();
            std::exit(0);
        }
        if (arg == "-w" || arg == "--whitelist") {
            whitelist_flag = true;
            continue;
        }
        if (arg == "--no-watch") {
            cfg.watcher = false;
            continue;
        }
        if (arg == "-p" || arg == "--port") {
            if (i + 1 >= argc) {
                std::cerr << "dokster: option '" << arg << "' requires an argument\n";
                std::exit(1);
            }
            try {
                int p = std::stoi(argv[++i]);
                if (p < 1 || p > 65535) throw std::out_of_range("");
                cfg.port = static_cast<std::uint16_t>(p);
            } catch (...) {
                std::cerr << "dokster: invalid port '" << argv[i] << "'\n";
                std::exit(1);
            }
            continue;
        }
        if (arg == "--host") {
            if (i + 1 >= argc) {
                std::cerr << "dokster: option '" << arg << "' requires an argument\n";
                std::exit(1);
            }
            cfg.host = argv[++i];
            continue;
        }
        if (arg == "-c" || arg == "--config") {
            if (i + 1 >= argc) {
                std::cerr << "dokster: option '" << arg << "' requires an argument\n";
                std::exit(1);
            }
            config_override = argv[++i];
            continue;
        }
        if (!arg.empty() && arg[0] == '-') {
            std::cerr << "dokster: unknown option '" << arg << "'\n";
            print_help(std::cerr);
            std::exit(1);
        }
        cfg.root = arg;
    }

    if (cfg.root.empty()) {
        cfg.root = fs::current_path();
    }
    std::error_code ec;
    cfg.root = fs::weakly_canonical(cfg.root, ec);
    if (ec) {
        std::cerr << "dokster: cannot resolve root '" << cfg.root.string()
                  << "': " << ec.message() << "\n";
        std::exit(2);
    }
    if (!fs::is_directory(cfg.root, ec)) {
        std::cerr << "dokster: root is not a directory: '" << cfg.root.string() << "'\n";
        std::exit(2);
    }

    FilterMode resolved_mode = whitelist_flag ? FilterMode::Whitelist : FilterMode::Blacklist;
    fs::path resolved_file;

    if (!config_override.empty()) {
        resolved_file = config_override;
        std::string fname = to_lower(config_override.filename().string());
        if (fname == ".doksterinclude") {
            resolved_mode = FilterMode::Whitelist;
        } else if (fname == ".doksterignore") {
            resolved_mode = FilterMode::Blacklist;
        }
    } else {
        if (fs::exists(cfg.root / ".doksterinclude")) {
            resolved_file = cfg.root / ".doksterinclude";
            resolved_mode = FilterMode::Whitelist;
        } else if (fs::exists(cfg.root / ".doksterignore")) {
            resolved_file = cfg.root / ".doksterignore";
            resolved_mode = FilterMode::Blacklist;
        }
    }

    if (resolved_mode == FilterMode::Whitelist && !resolved_file.empty()) {
        std::string fname = to_lower(resolved_file.filename().string());
        if (fname == ".doksterignore") {
            std::cerr << "dokster: --whitelist conflicts with .doksterignore at '"
                      << resolved_file.string() << "'\n"
                      << "        use .doksterinclude for whitelist mode, or remove --whitelist\n";
            std::exit(1);
        }
    }

    cfg.mode = resolved_mode;
    cfg.config_file = resolved_file;

    if (!cfg.config_file.empty() && fs::exists(cfg.config_file)) {
        cfg.patterns = read_pattern_file(cfg.config_file);
    }

    if (cfg.mode == FilterMode::Whitelist) {
        if (cfg.config_file.empty() || !fs::exists(cfg.config_file)) {
            std::cerr << "dokster: whitelist mode requires .doksterinclude (or --config <file>)\n";
            std::exit(1);
        }
        if (cfg.patterns.empty()) {
            std::cerr << "dokster: whitelist mode requires at least one pattern in '"
                      << cfg.config_file.string() << "'\n";
            std::exit(1);
        }
    }

    cfg.compiled = compile_patterns(cfg.patterns, cfg.mode);

    return cfg;
}

} // namespace dokster

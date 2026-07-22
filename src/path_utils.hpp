// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once
// #include <algorithm>
// #include <cctype>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>
#include "config.hpp"

namespace fs = std::filesystem;

namespace dokster {

inline std::vector<std::string> split_components(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == '/') {
            if (i > start) out.push_back(s.substr(start, i - start));
            start = i + 1;
        }
    }
    return out;
}

// Component-level glob match. Takes string_view so the hot loop in
// is_ignored can pass slices of the rel_str without allocating.
inline bool component_match(std::string_view pat, std::string_view comp) {
    size_t pi = 0, ti = 0;
    size_t pstar = std::string_view::npos, tstar = 0;
    while (ti < comp.size()) {
        if (pi < pat.size() && (pat[pi] == '?' || pat[pi] == comp[ti])) {
            ++pi; ++ti;
        } else if (pi < pat.size() && pat[pi] == '*') {
            pstar = pi++;
            tstar = ti;
        } else if (pstar != std::string_view::npos) {
            pi = pstar + 1;
            ti = ++tstar;
        } else {
            return false;
        }
    }
    while (pi < pat.size() && pat[pi] == '*') ++pi;
    return pi == pat.size();
}

inline bool glob_match(const std::string& pattern, const std::string& text, bool anchored = false) {
    auto pcomps = split_components(pattern);
    auto tcomps = split_components(text);
    if (pcomps.empty()) return tcomps.empty();

    size_t pi = 0;
    while (pi < pcomps.size() && pcomps[pi] == "**") ++pi;
    bool stripped_leading = (pi > 0);

    size_t pend = pcomps.size();
    while (pend > pi && pcomps[pend - 1] == "**") --pend;
    bool stripped_trailing = (pend < pcomps.size());

    if (pi == pend) return true;

    size_t core_len = pend - pi;
    size_t text_len = tcomps.size();
    if (core_len > text_len) return false;

    if (core_len == 1 && !stripped_leading && !stripped_trailing && !anchored) {
        for (const auto& t : tcomps) {
            if (component_match(pcomps[pi], t)) return true;
        }
        return false;
    }

    bool anchor_end = stripped_leading && !stripped_trailing;
    bool anchor_start = stripped_trailing && !stripped_leading;
    bool fully_anchored = !stripped_leading && !stripped_trailing && anchored;

    size_t start_min, start_max;
    if (anchor_end) {
        start_min = start_max = text_len - core_len;
    } else if (anchor_start) {
        start_min = start_max = 0;
    } else if (fully_anchored) {
        if (core_len != text_len) return false;
        start_min = start_max = 0;
    } else {
        if (core_len == 1) {
            // **/x/** form: core can be anywhere
            start_min = 0;
            start_max = text_len - core_len;
        } else {
            // Multi-component pattern with no **: anchored to root, exact length
            if (core_len != text_len) return false;
            start_min = start_max = 0;
        }
    }

    for (size_t start = start_min; start <= start_max; ++start) {
        bool ok = true;
        for (size_t k = 0; k < core_len; ++k) {
            if (!component_match(pcomps[pi + k], tcomps[start + k])) {
                ok = false;
                break;
            }
        }
        if (ok) return true;
    }
    return false;
}

inline bool pattern_matches(const CompiledPattern& pat, const std::string& rel_str,
                             std::string_view rel_sv, bool is_directory,
                             bool anchored = false) {
    if (pat.directory_only && !is_directory) return false;

    if (anchored) {
        return glob_match(pat.pattern, rel_str, true);
    }

    bool has_slash = pat.pattern.find('/') != std::string::npos;
    bool has_wildcard = pat.pattern.find('*') != std::string::npos
                     || pat.pattern.find('?') != std::string::npos;

    if (!has_slash) {
        size_t pos = 0;
        while (true) {
            size_t next = rel_sv.find('/', pos);
            size_t end = (next == std::string_view::npos) ? rel_sv.size() : next;
            std::string_view comp = rel_sv.substr(pos, end - pos);
            if (!comp.empty()) {
                if (!has_wildcard) {
                    if (comp == pat.pattern) return true;
                } else {
                    if (component_match(pat.pattern, comp)) return true;
                }
            }
            if (next == std::string_view::npos) break;
            pos = next + 1;
        }
        return false;
    }
    return glob_match(pat.pattern, rel_str, false);
}

inline bool is_ignored(const fs::path& abs_path, const fs::path& root,
                       const Config& cfg, bool is_directory) {
    fs::path rel = abs_path.lexically_relative(root);
    std::string rel_str = rel.generic_string();
    if (rel_str.empty() || rel_str == ".") return false;

    const auto& cp = cfg.compiled;
    std::string_view rel_sv(rel_str);

    if (cfg.mode == FilterMode::Blacklist) {
        if (cp.has_negation) {
            bool ignored = false;
            for (const auto& pat : cp.ordered) {
                if (pattern_matches(pat, rel_str, rel_sv, is_directory)) {
                    ignored = !pat.negated;
                }
            }
            return ignored;
        }

        // Fast path: O(1) hash lookup per component for exact bare names.
        // Allocation-free: we slice rel_sv with substr() (view, no copy).
        size_t pos = 0;
        while (true) {
            size_t next = rel_sv.find('/', pos);
            size_t end = (next == std::string_view::npos) ? rel_sv.size() : next;
            std::string_view comp = rel_sv.substr(pos, end - pos);
            if (!comp.empty()) {
                auto it = cp.exact_bare_names.find(comp);
                if (it != cp.exact_bare_names.end()
                    && (!it->second || is_directory)) {
                    return true;
                }
            }
            if (next == std::string_view::npos) break;
            pos = next + 1;
        }

        // Medium path: wildcard bare names (e.g. "*.tmp") per component.
        pos = 0;
        while (true) {
            size_t next = rel_sv.find('/', pos);
            size_t end = (next == std::string_view::npos) ? rel_sv.size() : next;
            std::string_view comp = rel_sv.substr(pos, end - pos);
            if (!comp.empty()) {
                for (const auto& pat : cp.wildcard_bare_names) {
                    if (pat.directory_only && !is_directory) continue;
                    if (component_match(pat.pattern, comp)) return true;
                }
            }
            if (next == std::string_view::npos) break;
            pos = next + 1;
        }

        // Slow path: anchored patterns (contain '/') against the full rel_str.
        for (const auto& pat : cp.anchored) {
            if (pat.directory_only && !is_directory) continue;
            if (glob_match(pat.pattern, rel_str, false)) return true;
        }
        return false;
    }

    // Whitelist: strict-anchored matching for every pattern. Patterns are
    // never transformed with the "/**" suffix here; users wanting "any
    // depth" in whitelist write "**/foo" explicitly. A file is "ignored"
    // (hidden) iff NO pattern matches it.
    if (cp.has_negation) {
        bool shown = false;
        for (const auto& pat : cp.ordered) {
            if (pattern_matches(pat, rel_str, rel_sv, is_directory, true)) {
                shown = !pat.negated;
            }
        }
        return !shown;
    }

    for (const auto& pat : cp.anchored) {
        if (glob_match(pat.pattern, rel_str, true)) return false;
    }
    for (const auto& pat : cp.wildcard_bare_names) {
        if (glob_match(pat.pattern, rel_str, true)) return false;
    }
    for (const auto& [name, dir_only] : cp.exact_bare_names) {
        if (dir_only && !is_directory) continue;
        if (glob_match(name, rel_str, true)) return false;
    }
    return true;
}

inline fs::path safe_resolve(const fs::path& root, const std::string& url_path) {
    std::string path = url_path;
    size_t q = path.find('?');
    if (q != std::string::npos) path = path.substr(0, q);
    size_t h = path.find('#');
    if (h != std::string::npos) path = path.substr(0, h);

    std::string decoded;
    decoded.reserve(path.size());
    for (size_t i = 0; i < path.size(); ++i) {
        if (path[i] == '%' && i + 2 < path.size()) {
            auto hex_val = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            int h1 = hex_val(path[i + 1]);
            int h2 = hex_val(path[i + 2]);
            if (h1 >= 0 && h2 >= 0) {
                decoded += static_cast<char>((h1 << 4) | h2);
                i += 2;
            } else {
                decoded += path[i];
            }
        } else if (path[i] == '+') {
            decoded += ' ';
        } else {
            decoded += path[i];
        }
    }

    size_t start = 0;
    while (start < decoded.size() && decoded[start] == '/') ++start;
    std::string rel = decoded.substr(start);
    if (rel.empty()) return {};

    fs::path candidate = root / rel;
    std::error_code ec;
    fs::path root_canon = fs::weakly_canonical(root, ec);
    if (ec) return {};
    fs::path cand_canon = fs::weakly_canonical(candidate, ec);
    if (ec) return {};

    auto rit = root_canon.begin();
    auto rend = root_canon.end();
    auto cit = cand_canon.begin();
    auto cend = cand_canon.end();
    while (rit != rend && cit != cend) {
        if (*rit != *cit) return {};
        ++rit; ++cit;
    }
    if (rit != rend) return {};

    return cand_canon;
}

} // namespace dokster

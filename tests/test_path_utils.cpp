// SPDX-License-Identifier: AGPL-3.0-or-later

#include "../src/path_utils.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <fstream>

namespace fs = std::filesystem;

void test_component_match() {
    assert(dokster::component_match("*.md", "test.md"));
    assert(dokster::component_match("*.md", "test.txt") == false);
    assert(dokster::component_match("build", "build"));
    assert(dokster::component_match("b*ld", "build"));
    assert(dokster::component_match("b?ild", "build"));
    assert(dokster::component_match("a?c", "abc"));
    assert(dokster::component_match("a?c", "abcd") == false);
    std::cout << "  component_match: OK\n";
}

void test_glob_match() {
    assert(dokster::glob_match("", ""));
    assert(dokster::glob_match("", "a") == false);
    assert(dokster::glob_match("a", "a"));
    assert(dokster::glob_match("a", "b") == false);
    assert(dokster::glob_match("build", "build"));
    assert(dokster::glob_match("build", "sub/build"));
    assert(dokster::glob_match("build", "sub/build/sub2"));
    assert(dokster::glob_match("build", "sub/notbuild") == false);

    assert(dokster::glob_match("**/build", "build"));
    assert(dokster::glob_match("**/build", "a/build"));
    assert(dokster::glob_match("**/build", "a/b/build"));
    assert(dokster::glob_match("**/build", "a/b/build/c") == false);

    assert(dokster::glob_match("*.md", "test.md"));
    assert(dokster::glob_match("*.md", "a/test.md"));
    assert(dokster::glob_match("*.md", "a/b/test.md"));
    assert(dokster::glob_match("*.md", "test.txt") == false);

    assert(dokster::glob_match("**/*.md", "a/b/test.md"));
    assert(dokster::glob_match("**/build/**", "a/build/c/d"));

    assert(dokster::glob_match("**", ""));
    assert(dokster::glob_match("**", "a"));
    assert(dokster::glob_match("**", "a/b/c"));

    // Multi-component patterns are anchored to the root (gitignore-canonical)
    assert(dokster::glob_match("sub/notes.md", "sub/notes.md"));
    assert(dokster::glob_match("sub/notes.md", "sub/sub/notes.md") == false);
    assert(dokster::glob_match("sub/notes.md", "a/sub/notes.md") == false);
    assert(dokster::glob_match("sub/notes.md", "sub/notes.md/foo") == false);
    assert(dokster::glob_match("a/b/c", "a/b/c"));
    assert(dokster::glob_match("a/b/c", "x/a/b/c") == false);
    assert(dokster::glob_match("a/b/c", "a/b/c/d") == false);

    assert(dokster::glob_match("a.md", "a.md", true));
    assert(dokster::glob_match("a.md", "sub/a.md", true) == false);
    assert(dokster::glob_match("sub/a.md", "sub/a.md", true));
    assert(dokster::glob_match("sub/a.md", "a.md", true) == false);
    assert(dokster::glob_match("*.md", "notes.md", true));
    assert(dokster::glob_match("*.md", "sub/notes.md", true) == false);
    assert(dokster::glob_match("**/a.md", "a.md", true));
    assert(dokster::glob_match("**/a.md", "sub/a.md", true));
    assert(dokster::glob_match("**/a.md", "a/b/c/a.md", true));
    assert(dokster::glob_match("public", "public", true));
    assert(dokster::glob_match("public", "public/x.md", true) == false);
    assert(dokster::glob_match("public/*", "public/x.md", true));
    assert(dokster::glob_match("public/*", "public/sub/x.md", true) == false);
    assert(dokster::glob_match("public/**", "public/x.md", true));
    assert(dokster::glob_match("public/**", "public/sub/x.md", true));
    assert(dokster::glob_match("**/public/**", "public/x.md", true));
    assert(dokster::glob_match("**/public/**", "a/public/x.md", true));

    std::cout << "  glob_match: OK\n";
}

void test_compile_patterns_blacklist() {
    using namespace dokster;

    // Bare name -> exact_bare_names
    {
        auto cp = compile_patterns({"build"}, FilterMode::Blacklist);
        assert(cp.exact_bare_names.size() == 1);
        assert(cp.exact_bare_names.count("build") == 1);
        assert(cp.exact_bare_names.at("build") == false);
        assert(cp.wildcard_bare_names.empty());
        assert(cp.anchored.empty());
    }

    // Trailing '/' -> directory_only
    {
        auto cp = compile_patterns({"build/"}, FilterMode::Blacklist);
        assert(cp.exact_bare_names.size() == 1);
        assert(cp.exact_bare_names.at("build") == true);
    }

    // Wildcard bare name -> wildcard_bare_names
    {
        auto cp = compile_patterns({"*.tmp", "temp_*"}, FilterMode::Blacklist);
        assert(cp.exact_bare_names.empty());
        assert(cp.wildcard_bare_names.size() == 2);
        assert(cp.wildcard_bare_names[0].pattern == "*.tmp");
        assert(cp.wildcard_bare_names[0].directory_only == false);
        assert(cp.wildcard_bare_names[1].pattern == "temp_*");
        assert(cp.wildcard_bare_names[1].directory_only == false);
        assert(cp.anchored.empty());
    }

    // Wildcard + trailing slash -> dir_only wildcard
    {
        auto cp = compile_patterns({"temp_*/"}, FilterMode::Blacklist);
        assert(cp.wildcard_bare_names.size() == 1);
        assert(cp.wildcard_bare_names[0].pattern == "temp_*");
        assert(cp.wildcard_bare_names[0].directory_only == true);
    }

    // Multi-component without leading '/' -> anchored as-is
    {
        auto cp = compile_patterns({"sub/build"}, FilterMode::Blacklist);
        assert(cp.exact_bare_names.empty());
        assert(cp.wildcard_bare_names.empty());
        assert(cp.anchored.size() == 1);
        assert(cp.anchored[0].pattern == "sub/build");
        assert(cp.anchored[0].directory_only == false);
    }

    // Leading '/' on simple dir name -> blacklist transforms to "name/**"
    {
        auto cp = compile_patterns({"/build"}, FilterMode::Blacklist);
        assert(cp.anchored.size() == 1);
        assert(cp.anchored[0].pattern == "build/**");
        assert(cp.anchored[0].directory_only == false);
    }

    // Leading '/' with trailing '/' -> "name/**", directory_only
    {
        auto cp = compile_patterns({"/build/"}, FilterMode::Blacklist);
        assert(cp.anchored.size() == 1);
        assert(cp.anchored[0].pattern == "build/**");
        assert(cp.anchored[0].directory_only == true);
    }

    // Leading '/' on specific path -> NOT transformed (already has slash after strip)
    {
        auto cp = compile_patterns({"/build/file.md"}, FilterMode::Blacklist);
        assert(cp.anchored.size() == 1);
        assert(cp.anchored[0].pattern == "build/file.md");
    }

    // Leading '/' on wildcard -> NOT transformed (already has wildcard)
    {
        auto cp = compile_patterns({"/build/*"}, FilterMode::Blacklist);
        assert(cp.anchored.size() == 1);
        assert(cp.anchored[0].pattern == "build/*");
    }

    // Mixed batch
    {
        auto cp = compile_patterns(
            {"build", "*.tmp", "sub/notes.md", "/dist", "/node_modules/"},
            FilterMode::Blacklist);
        assert(cp.exact_bare_names.size() == 1);
        assert(cp.exact_bare_names.count("build") == 1);
        assert(cp.wildcard_bare_names.size() == 1);
        assert(cp.wildcard_bare_names[0].pattern == "*.tmp");
        assert(cp.anchored.size() == 3);
        // sub/notes.md, dist/** (from /dist), node_modules/** with dir_only (from /node_modules/)
    }

    std::cout << "  compile_patterns (blacklist): OK\n";
}

void test_compile_patterns_whitelist() {
    using namespace dokster;

    // Whitelist: leading '/' does NOT trigger /** transform
    {
        auto cp = compile_patterns({"/build"}, FilterMode::Whitelist);
        // After stripping the leading '/', "build" is a bare name -> exact_bare_names
        assert(cp.exact_bare_names.count("build") == 1);
        assert(cp.anchored.empty());
        assert(cp.wildcard_bare_names.empty());
    }

    // Whitelist bare name "**/a.md" -> anchored
    {
        auto cp = compile_patterns({"**/a.md"}, FilterMode::Whitelist);
        assert(cp.anchored.size() == 1);
        assert(cp.anchored[0].pattern == "**/a.md");
    }

    // Whitelist bare name "a.md" -> exact
    {
        auto cp = compile_patterns({"a.md"}, FilterMode::Whitelist);
        assert(cp.exact_bare_names.count("a.md") == 1);
    }

    std::cout << "  compile_patterns (whitelist): OK\n";
}

void test_safe_resolve() {
    fs::path root = fs::temp_directory_path() / "dokster_test_resolve";
    fs::remove_all(root);
    fs::create_directories(root);
    fs::create_directories(root / "sub");
    { std::ofstream(root / "test.md") << "# Test"; }
    { std::ofstream(root / "sub" / "page.md") << "# Page"; }

    auto p1 = dokster::safe_resolve(root, "test.md");
    assert(!p1.empty());
    assert(p1.filename() == "test.md");

    auto p2 = dokster::safe_resolve(root, "sub/page.md");
    assert(p2.filename() == "page.md");

    auto p3 = dokster::safe_resolve(root, "../etc/passwd");
    assert(p3.empty());

    auto p4 = dokster::safe_resolve(root, "../../../../etc/passwd");
    assert(p4.empty());

    auto p5 = dokster::safe_resolve(root, "sub/../test.md");
    assert(p5.filename() == "test.md");

    auto p6 = dokster::safe_resolve(root, "missing.md");
    assert(!p6.empty());
    assert(!fs::is_regular_file(p6));

    auto p7 = dokster::safe_resolve(root, "");
    assert(p7.empty());

    fs::remove_all(root);
    std::cout << "  safe_resolve: OK\n";
}

void test_is_ignored_blacklist() {
    fs::path root = fs::temp_directory_path() / "dokster_test_ignore_bl";
    fs::remove_all(root);
    fs::create_directories(root);
    fs::create_directories(root / "build");
    fs::create_directories(root / "notes");
    fs::create_directories(root / ".git");
    { std::ofstream(root / "build" / "x.md") << "# x"; }
    { std::ofstream(root / "notes" / "y.md") << "# y"; }
    { std::ofstream(root / ".git" / "z.md") << "# z"; }

    dokster::Config cfg;
    cfg.root = root;
    cfg.mode = dokster::FilterMode::Blacklist;
    cfg.patterns = {"build", ".git", "node_modules"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);

    assert(dokster::is_ignored(root / "build" / "x.md", root, cfg, false) == true);
    assert(dokster::is_ignored(root / "notes" / "y.md", root, cfg, false) == false);
    assert(dokster::is_ignored(root / ".git" / "z.md", root, cfg, false) == true);
    assert(dokster::is_ignored(root, root, cfg, true) == false);

    cfg.patterns.push_back("*.tmp");
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);
    { std::ofstream(root / "scratch.tmp") << "x"; }
    assert(dokster::is_ignored(root / "scratch.tmp", root, cfg, false) == true);

    // Multi-component pattern is anchored to the root (gitignore-canonical)
    fs::create_directories(root / "notes" / "notes");
    { std::ofstream(root / "notes" / "notes" / "y.md") << "# y"; }
    cfg.patterns = {"notes/y.md"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);
    assert(dokster::is_ignored(root / "notes" / "y.md", root, cfg, false) == true);
    assert(dokster::is_ignored(root / "notes" / "notes" / "y.md", root, cfg, false) == false);

    fs::remove_all(root);
    std::cout << "  is_ignored blacklist: OK\n";
}

void test_is_ignored_blacklist_dir_only() {
    fs::path root = fs::temp_directory_path() / "dokster_test_ignore_dironly";
    fs::remove_all(root);
    fs::create_directories(root);
    fs::create_directories(root / "node_modules");
    fs::create_directories(root / "frontend" / "node_modules");
    { std::ofstream(root / "node_modules" / "index.js") << "js"; }
    { std::ofstream(root / "frontend" / "node_modules" / "react.js") << "js"; }

    dokster::Config cfg;
    cfg.root = root;
    cfg.mode = dokster::FilterMode::Blacklist;
    cfg.patterns = {"node_modules/"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);

    // A directory matching the bare-name dir_only pattern IS ignored
    assert(dokster::is_ignored(root / "node_modules", root, cfg, true) == true);
    assert(dokster::is_ignored(root / "frontend" / "node_modules", root, cfg, true) == true);
    // A regular file (sibling, not inside) with the same bare name is NOT ignored
    { std::ofstream(root / "stray_build") << "stray file with no extension"; }
    assert(dokster::is_ignored(root / "stray_build", root, cfg, false) == false);

    fs::remove_all(root);
    std::cout << "  is_ignored blacklist dir_only: OK\n";
}

void test_is_ignored_blacklist_anchored_prefix() {
    fs::path root = fs::temp_directory_path() / "dokster_test_ignore_anchored";
    fs::remove_all(root);
    fs::create_directories(root);
    fs::create_directories(root / "build");
    fs::create_directories(root / "build" / "sub");
    { std::ofstream(root / "build" / "x.md") << "x"; }
    { std::ofstream(root / "build" / "sub" / "y.md") << "y"; }

    dokster::Config cfg;
    cfg.root = root;
    cfg.mode = dokster::FilterMode::Blacklist;
    cfg.patterns = {"/build"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);

    // /build gets transformed to build/** in blacklist mode (gitignore-canonical)
    assert(dokster::is_ignored(root / "build", root, cfg, true) == true);
    assert(dokster::is_ignored(root / "build" / "x.md", root, cfg, false) == true);
    assert(dokster::is_ignored(root / "build" / "sub" / "y.md", root, cfg, false) == true);
    // A sibling directory at a deeper path is not affected
    fs::create_directories(root / "src" / "build");
    assert(dokster::is_ignored(root / "src" / "build" / "z.md", root, cfg, false) == false);

    fs::remove_all(root);
    std::cout << "  is_ignored blacklist anchored prefix: OK\n";
}

void test_compile_patterns_negation() {
    using namespace dokster;

    // Negation detected -> has_negation, ordered populated
    {
        auto cp = compile_patterns({"build/**", "!build/important.md"}, FilterMode::Blacklist);
        assert(cp.has_negation == true);
        assert(cp.ordered.size() == 2);
        assert(cp.ordered[0].pattern == "build/**");
        assert(cp.ordered[0].negated == false);
        assert(cp.ordered[1].pattern == "build/important.md");
        assert(cp.ordered[1].negated == true);
    }

    // No negation -> has_negation false, ordered empty, buckets used
    {
        auto cp = compile_patterns({"build", "*.tmp"}, FilterMode::Blacklist);
        assert(cp.has_negation == false);
        assert(cp.ordered.empty());
        assert(cp.exact_bare_names.count("build") == 1);
        assert(cp.wildcard_bare_names.size() == 1);
    }

    // Negation suppresses bucket assignment for that pattern only
    {
        auto cp = compile_patterns({"build", "!important", "*.tmp"}, FilterMode::Blacklist);
        assert(cp.has_negation == true);
        assert(cp.ordered.size() == 3);
        // Non-negated patterns still go in buckets
        assert(cp.exact_bare_names.count("build") == 1);
        assert(cp.wildcard_bare_names.size() == 1);
    }

    std::cout << "  compile_patterns (negation): OK\n";
}

void test_is_ignored_negation() {
    fs::path root = fs::temp_directory_path() / "dokster_test_negation";
    fs::remove_all(root);
    fs::create_directories(root);
    fs::create_directories(root / "build");
    fs::create_directories(root / "docs");
    { std::ofstream(root / "build" / "important.md") << "# important"; }
    { std::ofstream(root / "build" / "other.md") << "# other"; }
    { std::ofstream(root / "docs" / "readme.md") << "# readme"; }
    { std::ofstream(root / "docs" / "index.md") << "# index"; }

    dokster::Config cfg;
    cfg.root = root;
    cfg.mode = dokster::FilterMode::Blacklist;

    // Negation: deny all .md in build, allow important.md
    cfg.patterns = {"build/**", "!build/important.md"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);
    assert(cfg.compiled.has_negation == true);
    assert(dokster::is_ignored(root / "build" / "other.md", root, cfg, false) == true);
    assert(dokster::is_ignored(root / "build" / "important.md", root, cfg, false) == false);

    // Negation with wildcard bare name
    cfg.patterns = {"*.md", "!index.md"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);
    assert(dokster::is_ignored(root / "docs" / "readme.md", root, cfg, false) == true);
    assert(dokster::is_ignored(root / "docs" / "index.md", root, cfg, false) == false);

    // Order matters: later pattern wins
    cfg.patterns = {"!build/important.md", "build/**"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);
    assert(dokster::is_ignored(root / "build" / "important.md", root, cfg, false) == true);

    // Negation only affects the specific path, others still denied
    cfg.patterns = {"build/**", "!build/important.md"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);
    assert(dokster::is_ignored(root / "build" / "other.md", root, cfg, false) == true);
    assert(dokster::is_ignored(root / "docs" / "readme.md", root, cfg, false) == false);

    fs::remove_all(root);
    std::cout << "  is_ignored negation: OK\n";
}

void test_is_ignored_whitelist() {
    fs::path root = fs::temp_directory_path() / "dokster_test_ignore_wl";
    fs::remove_all(root);
    fs::create_directories(root);
    fs::create_directories(root / "public");
    fs::create_directories(root / "private");
    fs::create_directories(root / "sub");
    fs::create_directories(root / "sub" / "nested");
    { std::ofstream(root / "public" / "x.md") << "# x"; }
    { std::ofstream(root / "private" / "y.md") << "# y"; }
    { std::ofstream(root / "sub" / "a.md") << "# a"; }
    { std::ofstream(root / "sub" / "nested" / "deep.md") << "# deep"; }

    dokster::Config cfg;
    cfg.root = root;
    cfg.mode = dokster::FilterMode::Whitelist;

    cfg.patterns = {"public"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);
    assert(dokster::is_ignored(root / "public" / "x.md", root, cfg, false) == true);
    assert(dokster::is_ignored(root / "private" / "y.md", root, cfg, false) == true);

    cfg.patterns = {"**/public/**"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);
    assert(dokster::is_ignored(root / "public" / "x.md", root, cfg, false) == false);
    assert(dokster::is_ignored(root / "private" / "y.md", root, cfg, false) == true);

    cfg.patterns = {"public/x.md"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);
    assert(dokster::is_ignored(root / "public" / "x.md", root, cfg, false) == false);
    assert(dokster::is_ignored(root / "private" / "y.md", root, cfg, false) == true);

    cfg.patterns = {"a.md"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);
    assert(dokster::is_ignored(root / "sub" / "a.md", root, cfg, false) == true);
    assert(dokster::is_ignored(root / "sub" / "nested" / "deep.md", root, cfg, false) == true);

    cfg.patterns = {"**/a.md"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);
    assert(dokster::is_ignored(root / "sub" / "a.md", root, cfg, false) == false);
    assert(dokster::is_ignored(root / "sub" / "nested" / "deep.md", root, cfg, false) == true);

    cfg.patterns = {"sub/a.md"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);
    assert(dokster::is_ignored(root / "sub" / "a.md", root, cfg, false) == false);
    assert(dokster::is_ignored(root / "sub" / "nested" / "deep.md", root, cfg, false) == true);

    // Whitelist leading '/' passes through unchanged (no /** transform)
    cfg.patterns = {"/public"};
    cfg.compiled = dokster::compile_patterns(cfg.patterns, cfg.mode);
    assert(dokster::is_ignored(root / "public" / "x.md", root, cfg, false) == true);
    assert(dokster::is_ignored(root / "private" / "y.md", root, cfg, false) == true);

    fs::remove_all(root);
    std::cout << "  is_ignored whitelist: OK\n";
}

int main() {
    std::cout << "test_path_utils:\n";
    test_component_match();
    test_glob_match();
    test_compile_patterns_blacklist();
    test_compile_patterns_whitelist();
    test_compile_patterns_negation();
    test_safe_resolve();
    test_is_ignored_blacklist();
    test_is_ignored_negation();
    test_is_ignored_blacklist_dir_only();
    test_is_ignored_blacklist_anchored_prefix();
    test_is_ignored_whitelist();
    std::cout << "All test_path_utils tests passed!\n";
    return 0;
}

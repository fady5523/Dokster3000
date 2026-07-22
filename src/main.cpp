// SPDX-License-Identifier: AGPL-3.0-or-later

#include <iostream>
#include <fstream>
#include <filesystem>
#include <thread>
#include <vector>
#include <mutex>
#include <algorithm>
#include <atomic>
#include <csignal>
#include <cerrno>
// #include <cstring>
#include <poll.h>
#include <map>
#include <sys/inotify.h>
#include <unistd.h>
#include "App.h"
#include "renderer.hpp"
#include "template.hpp"
#include "fs_utils.hpp"
#include "config.hpp"
#include "path_utils.hpp"

namespace fs = std::filesystem;

std::vector<uWS::WebSocket<false, true, void*>*> clients;
std::mutex clients_mutex;
std::atomic<bool> g_shutdown{false};
std::string g_file_tree_cache;
std::mutex g_file_tree_mutex;

void broadcast_tree(const dokster::Config& cfg) {
    {
        std::lock_guard<std::mutex> tree_lock(g_file_tree_mutex);
        g_file_tree_cache = dokster::get_file_tree_json(cfg.root, cfg);
    }
    std::lock_guard<std::mutex> clients_lock(clients_mutex);
    for (auto* c : clients) {
        c->send("TREE:" + g_file_tree_cache, uWS::OpCode::TEXT);
        c->send("REFRESH", uWS::OpCode::TEXT);
    }
}

void add_watch_recursive(int fd, const fs::path& dir, const dokster::Config& cfg,
                         std::map<int, fs::path>& watches) {
    if (dokster::is_ignored(dir, cfg.root, cfg, true)) return;
    int wd = inotify_add_watch(fd, dir.c_str(),
        IN_CLOSE_WRITE | IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO);
    if (wd >= 0) watches[wd] = dir;

    std::error_code ec;
    for (auto it = fs::directory_iterator(dir, ec);
         !ec && it != fs::directory_iterator();
         it.increment(ec)) {
        if (it->is_directory(ec)) {
            add_watch_recursive(fd, it->path(), cfg, watches);
        }
    }
}

void start_watcher(const dokster::Config& cfg) {
    int fd = inotify_init();
    if (fd < 0) {
        perror("dokster: inotify_init");
        return;
    }

    std::map<int, fs::path> watches;
    add_watch_recursive(fd, cfg.root, cfg, watches);
    if (watches.empty()) {
        std::cerr << "dokster: warning: failed to watch '" << cfg.root.string() << "'\n";
    }

    char buffer[4096];
    while (!g_shutdown.load()) {
        int length = read(fd, buffer, sizeof(buffer));
        if (length < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (length == 0) break;

        int i = 0;
        while (i < length) {
            auto* ev = reinterpret_cast<inotify_event*>(&buffer[i]);
            if (ev->len > 0 && (ev->mask & IN_ISDIR)) {
                if (ev->mask & (IN_CREATE | IN_MOVED_TO)) {
                    auto pit = watches.find(ev->wd);
                    if (pit != watches.end()) {
                        fs::path new_dir = pit->second / ev->name;
                        if (!dokster::is_ignored(new_dir, cfg.root, cfg, true)) {
                            int nwd = inotify_add_watch(fd, new_dir.c_str(),
                                IN_CLOSE_WRITE | IN_CREATE | IN_DELETE |
                                IN_MOVED_FROM | IN_MOVED_TO);
                            if (nwd >= 0) watches[nwd] = new_dir;
                        }
                    }
                } else if (ev->mask & (IN_DELETE | IN_MOVED_FROM)) {
                    auto pit = watches.find(ev->wd);
                    if (pit != watches.end()) {
                        fs::path gone = pit->second / ev->name;
                        for (auto wit = watches.begin(); wit != watches.end(); ++wit) {
                            if (wit->second == gone) {
                                inotify_rm_watch(fd, wit->first);
                                watches.erase(wit);
                                break;
                            }
                        }
                    }
                }
            }
            i += sizeof(inotify_event) + ev->len;
        }

        broadcast_tree(cfg);
    }

    for (auto& [wd, path] : watches) {
        inotify_rm_watch(fd, wd);
    }
    close(fd);
}

void signal_handler(int) {
    g_shutdown.store(true);
    _exit(0);
}

int main(int argc, char** argv) {
    dokster::Config cfg = dokster::parse_config(argc, argv);

    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);
    std::signal(SIGPIPE, SIG_IGN);

    std::cout << "dokster " << dokster::kVersion << "\n"
              << "  root: " << cfg.root.string() << "\n"
              << "  mode: " << (cfg.mode == dokster::FilterMode::Blacklist
                                ? "blacklist" : "whitelist")
              << " (" << cfg.patterns.size() << " pattern"
              << (cfg.patterns.size() == 1 ? "" : "s") << ")\n"
              << "  bind: " << cfg.host << ":" << cfg.port << "\n";

    g_file_tree_cache = dokster::get_file_tree_json(cfg.root, cfg);

    if (cfg.watcher) {
        std::thread watcher_thread(start_watcher, std::ref(cfg));
        watcher_thread.detach();
    } else {
        std::cout << "  watcher: disabled\n";
    }

    uWS::App()
        .get("/custom.css", [&cfg](auto *res, auto *req) {
            fs::path css_path = cfg.root / "custom.css";
            if (fs::is_regular_file(css_path)) {
                std::ifstream file(css_path);
                std::string content((std::istreambuf_iterator<char>(file)),
                                    std::istreambuf_iterator<char>());
                res->writeHeader("Content-Type", "text/css")->end(content);
            } else {
                res->end("");
            }
        })
        .get("/*", [&cfg](auto *res, auto *req) {
            std::string url = std::string(req->getUrl());
            std::string rel;
            if (url == "/" || url.empty()) {
                rel = "index";
            } else {
                rel = url.substr(1);
                while (!rel.empty() && rel.back() == '/') rel.pop_back();
                if (rel.empty()) rel = "index";
            }
            if (rel.size() < 3 || rel.substr(rel.size() - 3) != ".md") {
                rel += ".md";
            }

            fs::path resolved = dokster::safe_resolve(cfg.root, rel);
            if (resolved.empty() || !fs::is_regular_file(resolved)) {
                res->writeStatus("404 Not Found")
                    ->end(dokster::wrap_html("<h1>404 Not Found</h1><p>File not found</p>"));
                return;
            }
            if (dokster::is_ignored(resolved, cfg.root, cfg, false)) {
                res->writeStatus("404 Not Found")
                    ->end(dokster::wrap_html("<h1>404 Not Found</h1><p>File not found</p>"));
                return;
            }

            std::ifstream file(resolved);
            if (!file) {
                res->writeStatus("500 Internal Server Error")
                    ->end(dokster::wrap_html("<h1>500</h1><p>Failed to read file</p>"));
                return;
            }
            std::string content((std::istreambuf_iterator<char>(file)),
                                std::istreambuf_iterator<char>());
            std::string html = dokster::render_markdown(content);
            res->writeHeader("Content-Type", "text/html; charset=utf-8")
                ->end(dokster::wrap_html(html));
        })
        .ws<void*>("/ws", {
            .open = [](auto *ws) {
                std::string snapshot;
                {
                    std::lock_guard<std::mutex> lock(g_file_tree_mutex);
                    snapshot = g_file_tree_cache;
                }
                ws->send("TREE:" + snapshot, uWS::OpCode::TEXT);
                std::lock_guard<std::mutex> lock(clients_mutex);
                clients.push_back(ws);
            },
            .close = [](auto *ws, int code, std::string_view message) {
                std::lock_guard<std::mutex> lock(clients_mutex);
                clients.erase(std::remove(clients.begin(), clients.end(), ws),
                              clients.end());
            }
        })
        .listen(cfg.host, cfg.port, [cfg](auto *listen_socket) {
            if (listen_socket) {
                std::cout << "  listening on http://" << cfg.host << ":" << cfg.port << "\n";
            } else {
                std::cerr << "dokster: failed to listen on " << cfg.host << ":" << cfg.port << "\n";
                std::exit(1);
            }
        })
        .run();

    return 0;
}

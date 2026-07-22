// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once
#include <filesystem>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include "config.hpp"
#include "path_utils.hpp"

namespace fs = std::filesystem;

namespace dokster {
    struct Node {
        std::string name;
        std::string path;
        bool is_file;
        std::map<std::string, std::unique_ptr<Node>> children;

        Node(std::string n, std::string p, bool f) : name(n), path(p), is_file(f) {}
    };

    inline void to_json(const Node& node, std::stringstream& ss) {
        ss << "{";
        ss << "\"name\":\"" << node.name << "\",";
        ss << "\"path\":\"" << node.path << "\",";
        ss << "\"is_file\":" << (node.is_file ? "true" : "false") << ",";
        ss << "\"children\":[";
        bool first = true;
        for (auto const& [name, child] : node.children) {
            if (!first) ss << ",";
            to_json(*child, ss);
            first = false;
        }
        ss << "]";
        ss << "}";
    }

    inline std::string get_file_tree_json(const fs::path& root, const Config& cfg) {
        Node root_node("root", "", false);

        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(root, ec);
             !ec && it != fs::recursive_directory_iterator();
             it.increment(ec)) {
            const auto& entry = *it;

            bool is_dir = entry.is_directory(ec);
            if (dokster::is_ignored(entry.path(), root, cfg, is_dir)) {
                if (is_dir && cfg.mode == dokster::FilterMode::Blacklist) {
                    it.disable_recursion_pending();
                }
                continue;
            }

            if (!entry.is_regular_file(ec)) continue;
            if (entry.path().extension() != ".md") continue;

            fs::path rel = entry.path().lexically_relative(root);
            Node* current = &root_node;
            std::string current_acc_path;
            for (auto pit = rel.begin(); pit != rel.end(); ++pit) {
                std::string part = pit->string();
                if (!current_acc_path.empty()) current_acc_path += "/";
                current_acc_path += part;
                bool is_last = (std::next(pit) == rel.end());
                if (current->children.find(part) == current->children.end()) {
                    current->children[part] = std::make_unique<Node>(part, current_acc_path, is_last);
                }
                current = current->children[part].get();
            }
        }

        std::stringstream ss;
        to_json(root_node, ss);
        return ss.str();
    }
}

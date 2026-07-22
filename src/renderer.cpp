// SPDX-License-Identifier: AGPL-3.0-or-later

#include "renderer.hpp"
#include "md4c-html.h"
// #include <iostream>
#include <algorithm>
#include <regex>

namespace dokster {
    void process_output(const MD_CHAR* text, MD_SIZE size, void* userdata) {
        auto* out = static_cast<std::string*>(userdata);
        out->append(text, size);
    }

    std::string url_encode(const std::string& s) {
        std::string out;
        for (char c : s) {
            if (c == ' ') {
                out += "%20";
            } else {
                out += c;
            }
        }
        return out;
    }

    std::string resolve_wikilinks(std::string content) {
        std::regex wikilink_regex("\\[\\[([^\\]]+)\\]\\]");
        std::string result = content;
        auto words_begin = std::sregex_iterator(content.begin(), content.end(), wikilink_regex);
        auto words_end = std::sregex_iterator();

        std::string processed;
        size_t last_pos = 0;
        for (std::sregex_iterator i = words_begin; i != words_end; ++i) {
            std::smatch match = *i;
            processed += content.substr(last_pos, match.position() - last_pos);
            std::string link_name = match[1].str();
            processed += "<a href=\"/" + url_encode(link_name) + "\">" + link_name + "</a>";
            last_pos = match.position() + match.length();
        }
        processed += content.substr(last_pos);
        return processed;
    }

    std::string add_heading_anchors(std::string html) {
        std::regex heading_regex("<h([1-6])>([^<]+)</h\\1>");
        std::string result;
        size_t last_pos = 0;
        for (auto it = std::sregex_iterator(html.begin(), html.end(), heading_regex);
             it != std::sregex_iterator(); ++it) {
            std::smatch m = *it;
            result += html.substr(last_pos, m.position() - last_pos);
            std::string id = m[2].str();
            std::transform(id.begin(), id.end(), id.begin(),
                [](unsigned char c){ return std::tolower(c); });
            std::replace(id.begin(), id.end(), ' ', '-');
            result += "<h" + m[1].str() + " id=\"" + id + "\">" + m[2].str() + "</h" + m[1].str() + ">";
            last_pos = m.position() + m.length();
        }
        result += html.substr(last_pos);
        return result;
    }

    std::string render_markdown(const std::string& md_content) {
        std::string preprocessed = resolve_wikilinks(md_content);
        std::string html;
        md_html(preprocessed.c_str(), preprocessed.size(), process_output, &html, MD_DIALECT_GITHUB, 0);
        return add_heading_anchors(html);
    }
}

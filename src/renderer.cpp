// SPDX-License-Identifier: AGPL-3.0-or-later

#include "renderer.hpp"
#include "md4c-html.h"
#include <algorithm>
#include <cctype>

namespace dokster {
    void process_output(const MD_CHAR* text, MD_SIZE size, void* userdata) {
        auto* out = static_cast<std::string*>(userdata);
        out->append(text, size);
    }

    std::string url_encode(const std::string& s) {
        std::string out;
        out.reserve(s.size());
        for (char c : s) {
            if (c == ' ') {
                out += "%20";
            } else {
                out += c;
            }
        }
        return out;
    }

    std::string resolve_wikilinks(const std::string& content) {
        if (content.find("[[") == std::string::npos) {
            return content;
        }

        std::string result;
        result.reserve(content.size());
        size_t last = 0;

        while (true) {
            auto open = content.find("[[", last);
            if (open == std::string::npos) break;

            auto close = content.find("]]", open + 2);
            if (close == std::string::npos) break;

            result.append(content, last, open - last);
            result += "<a href=\"/";
            for (size_t i = open + 2; i < close; ++i) {
                if (content[i] == ' ') result += "%20";
                else result += content[i];
            }
            result += "\">";
            result.append(content, open + 2, close - open - 2);
            result += "</a>";

            last = close + 2;
        }

        result.append(content, last, content.size() - last);
        return result;
    }

    std::string add_heading_anchors(const std::string& html) {
        if (html.find("<h") == std::string::npos) {
            return html;
        }

        std::string result;
        result.reserve(html.size());
        size_t last = 0;

        while (true) {
            auto open = html.find("<h", last);
            if (open == std::string::npos) break;
            if (open + 3 >= html.size()) break;

            char level = html[open + 2];
            if (level < '1' || level > '6') {
                last = open + 1;
                continue;
            }
            if (html[open + 3] != '>') {
                last = open + 1;
                continue;
            }

            std::string close_tag = "</h";
            close_tag += level;
            close_tag += ">";

            auto close = html.find(close_tag, open + 4);
            if (close == std::string::npos) {
                last = open + 1;
                continue;
            }

            std::string text = html.substr(open + 4, close - open - 4);
            std::string id = text;
            std::transform(id.begin(), id.end(), id.begin(),
                [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
            std::replace(id.begin(), id.end(), ' ', '-');

            result.append(html, last, open - last);
            result += "<h";
            result += level;
            result += " id=\"";
            result += id;
            result += "\">";
            result += text;
            result += "</h";
            result += level;
            result += ">";

            last = close + close_tag.size();
        }

        result.append(html, last, html.size() - last);
        return result;
    }

    std::string render_markdown(const std::string& md_content) {
        std::string preprocessed = resolve_wikilinks(md_content);
        std::string html;
        md_html(preprocessed.c_str(), preprocessed.size(), process_output, &html, MD_DIALECT_GITHUB, 0);
        return add_heading_anchors(html);
    }
}

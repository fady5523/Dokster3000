// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once
#include <string>

namespace dokster {
    std::string render_markdown(const std::string& md_content);
    std::string url_encode(const std::string& s);
    std::string resolve_wikilinks(const std::string& content);
}

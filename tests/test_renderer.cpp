// SPDX-License-Identifier: AGPL-3.0-or-later

#include "../src/renderer.hpp"
#include <iostream>
#include <cassert>

int main() {
    // Test basic markdown
    {
        std::string md = "# Hello\nThis is **bold**.";
        std::string html = dokster::render_markdown(md);
        assert(html.find("<h1 id=\"hello\">Hello</h1>") != std::string::npos);
        assert(html.find("<strong>bold</strong>") != std::string::npos);
    }

    // Test wikilinks
    {
        std::string md = "Check out [[My Page]].";
        std::string html = dokster::render_markdown(md);
        assert(html.find("<a href=\"/My%20Page\">My Page</a>") != std::string::npos);
    }

    // Test url_encode
    {
        assert(dokster::url_encode("My Page") == "My%20Page");
        assert(dokster::url_encode("Hello World") == "Hello%20World");
    }

    std::cout << "All tests passed!" << std::endl;
    return 0;
}

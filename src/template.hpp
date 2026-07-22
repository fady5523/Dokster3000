// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once
#include <string>

namespace dokster {
    const std::string HTML_TEMPLATE = R"dokster(
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>Dokster3000</title>
    <link rel="stylesheet" href="/custom.css">
    <style>
        body { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Helvetica, Arial, sans-serif; line-height: 1.6; color: #333; margin: 0; display: flex; min-height: 100vh; }
        #sidebar { width: 200px; flex-shrink: 0; border-right: 1px solid #eee; padding: 1.5rem 2rem; position: sticky; top: 0; height: 100vh; overflow-y: auto; }
        #content { flex: 1; padding: 3rem 4rem; min-width: 0; }
        #content > p, #content > h1, #content > h2, #content > h3,
        #content > h4, #content > h5, #content > h6,
        #content > ul, #content > ol, #content > blockquote { max-width: 75ch; }
        #content > pre, #content > table { max-width: 100%; }
        pre { background: #f6f8fa; padding: 1rem; overflow: auto; }
        a { color: #0366d6; text-decoration: none; }
        a:hover { text-decoration: underline; }
        ul { list-style: none; padding-left: 1.2rem; margin: 0.2rem 0; }
        .folder { font-weight: bold; cursor: pointer; color: #666; margin-top: 0.5rem; }
        .folder::before { content: ""; font-size: 0.8em; }
        .file::before { content: ""; font-size: 0.8em; }
    </style>
</head>
<body>
    <div id="sidebar">
        <h3>Dokster3000</h3>
        <input type="text" id="search" placeholder="Search... (Ctrl+K)" style="width: 100%; margin-bottom: 1rem;">
        <div id="file-tree">
            <!-- Files will be here -->
        </div>
    </div>
    <div id="content">
        {{CONTENT}}
    </div>
    <script>
        const ws = new WebSocket('ws://' + location.host + '/ws');
        let allFiles = [];
        let allTree  = null;

        function applyTree(tree) {
            allTree = tree;
            const container = document.querySelector('#file-tree');
            container.innerHTML = renderTree(tree);
            const files = [];
            (function walk(n) {
                if (n.is_file) files.push(n.path);
                for (const c of n.children) walk(c);
            })(tree);
            allFiles = files;
        }

        ws.onmessage = (event) => {
            if (event.data === 'REFRESH') {
                console.log('Refreshing content...');
                fetch(location.href)
                    .then(response => response.text())
                    .then(html => {
                        const parser = new DOMParser();
                        const doc = parser.parseFromString(html, 'text/html');
                        document.querySelector('#content').innerHTML = doc.querySelector('#content').innerHTML;
                    });
            } else if (event.data.startsWith('TREE:')) {
                applyTree(JSON.parse(event.data.substring(5)));
            }
        };
        ws.onopen = () => console.log('WS connected');
        ws.onclose = () => console.log('WS disconnected');

        function renderTree(node) {
            if (node.is_file) {
                const name = node.name.replace('.md', '').replace(/_/g, ' ');
                const slug = node.path.replace('.md', '');
                return `<li class="file"><a href="/${slug}">${name}</a></li>`;
            } else {
                let html = '';
                if (node.name !== 'root') {
                    html += `<li class="folder">${node.name}</li>`;
                }
                html += '<ul>';
                for (const child of node.children) {
                    html += renderTree(child);
                }
                html += '</ul>';
                return html;
            }
        }

        document.querySelector('#search').addEventListener('input', (e) => {
            const query = e.target.value.toLowerCase();
            const filtered = allFiles.filter(f => f.toLowerCase().includes(query));
            const list = document.querySelector('#file-tree');
            if (query === "") {
                if (allTree) list.innerHTML = renderTree(allTree);
            } else {
                list.innerHTML = '<ul>' + filtered.map(f => {
                    const name = f.replace('.md', '').replace(/_/g, ' ');
                    const slug = f.replace('.md', '');
                    return `<li class="file"><a href="/${slug}">${name}</a></li>`;
                }).join('') + '</ul>';
            }
        });

        window.addEventListener('keydown', (e) => {
            if (e.ctrlKey && e.key === 'k') {
                e.preventDefault();
                document.querySelector('#search').focus();
            }
        });
    </script>
</body>
</html>
)dokster";

    inline std::string wrap_html(const std::string& content) {
        std::string result = HTML_TEMPLATE;
        size_t pos = result.find("{{CONTENT}}");
        if (pos != std::string::npos) {
            result.replace(pos, 11, content);
        }
        return result;
    }
}

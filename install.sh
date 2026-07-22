#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later

set -euo pipefail

PREFIX="${1:-${PREFIX:-$HOME/.local}}"
DESTDIR="${DESTDIR:-}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${BUILD_DIR:-$SCRIPT_DIR/build}"
BIN="$BUILD_DIR/dokster"
MAN="$SCRIPT_DIR/man/dokster.1"

if [[ ! -x "$BIN" ]]; then
    echo "error: $BIN not found or not executable. Run 'cmake --build $BUILD_DIR' first." >&2
    exit 1
fi

install -d "$DESTDIR$PREFIX/bin"
install -m 0755 "$BIN" "$DESTDIR$PREFIX/bin/dokster"
echo "installed: $DESTDIR$PREFIX/bin/dokster"

if [[ -f "$MAN" ]]; then
    install -d "$DESTDIR$PREFIX/share/man/man1"
    install -m 0644 "$MAN" "$DESTDIR$PREFIX/share/man/man1/dokster.1"
    echo "installed: $DESTDIR$PREFIX/share/man/man1/dokster.1"
else
    echo "warning: $MAN not found, skipping man page" >&2
fi

case ":$PATH:" in
    *":$PREFIX/bin:"*) ;;
    *) echo "hint: $PREFIX/bin is not on your PATH. Add: export PATH=\"$PREFIX/bin:\$PATH\"" ;;
esac

echo "done."

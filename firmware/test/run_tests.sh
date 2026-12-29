#!/bin/sh
# Builds and runs the decoder test on a PC. Requires g++.
set -e
DIR="$(cd "$(dirname "$0")" && pwd)"
g++ -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined \
    -o "$DIR/test_parser" "$DIR/test_parser.cpp" "$DIR/../main/han_parser.cpp"
"$DIR/test_parser" "$@"

# Edge cases: overflowing values, impossible element counts, corrupt length in the stream
g++ -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -o "$DIR/test_edge" "$DIR/test_edge.cpp" "$DIR/../main/han_parser.cpp"
"$DIR/test_edge"

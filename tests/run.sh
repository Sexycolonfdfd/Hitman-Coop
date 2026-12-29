#!/bin/sh
# Tests for this mod's own code. The engine in vendor/ is not run here.
set -e
cd "$(dirname "$0")"
F="-std=c++20 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fsanitize=address,undefined -g -I../vendor/hitman-coop"
g++ $F core_tests.cpp ../src/CodeSocket.cpp -o /tmp/coop_core && /tmp/coop_core
g++ $F -DCOFL_FAKE_GAME -Ifake_game plugin_tests.cpp ../src/CodeSocket.cpp -o /tmp/coop_plugin && /tmp/coop_plugin

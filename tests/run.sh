#!/bin/sh
set -e
cd "$(dirname "$0")"
g++ -std=c++20 -I../vendor/hitman-coop -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -g core_tests.cpp ../src/UdpSocket.cpp -o /tmp/coop_core && /tmp/coop_core
g++ -std=c++20 -I../vendor/hitman-coop -Wall -fsanitize=address,undefined -g -DCOFL_FAKE_GAME -Ifake_game plugin_tests.cpp ../src/UdpSocket.cpp -o /tmp/coop_plugin && /tmp/coop_plugin

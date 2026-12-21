#!/bin/sh
# POSIX test harness including the ESP clock's libc timezone simulation.
set -eu
out=$(mktemp -d)
trap 'rm -f "$out/trailer" "$out/transport" "$out/network" "$out/clock"; rmdir "$out"' EXIT
compile() {
    g++ -std=c++11 -Wall -Wextra -Werror "$@" -Ifirmware/include
}
for test in trailer transport; do
    compile -Itests/ota "tests/ota/test_$test.cpp" -o "$out/$test"
    "$out/$test"
done
compile -Itests/network/sim tests/network/sim/test_network.cpp -o "$out/network"
for test in migration change timeout setup outage damaged corrupt failed-save clock; do
    "$out/network" "$test"
done
compile -Itests/clock -Ifirmware/src tests/clock/test_clock.cpp firmware/src/ClockService.cpp -o "$out/clock"
"$out/clock"
"$out/clock" restored
echo "Host OTA, network and clock checks passed"

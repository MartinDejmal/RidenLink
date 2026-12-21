#!/bin/sh
# POSIX test harness including the ESP clock's libc timezone simulation.
set -eu
out=$(mktemp -d)
trap 'rm -f "$out/trailer" "$out/transport" "$out/network" "$out/clock" "$out/memory" "$out/startup" "$out/settings" "$out/listeners"; rmdir "$out"' EXIT
compile() {
    g++ -std=c++11 -Wall -Wextra -Werror "$@" -Ifirmware/include
}
for test in trailer transport; do
    compile -Itests/ota "tests/ota/test_$test.cpp" -o "$out/$test"
    "$out/$test"
done
compile -Itests/network/sim tests/network/sim/test_network.cpp -o "$out/network"
for test in migration change timeout setup outage damaged corrupt failed-save clock protocols; do
    "$out/network" "$test"
done
compile -Itests/clock -Ifirmware/src tests/clock/test_clock.cpp firmware/src/ClockService.cpp -o "$out/clock"
"$out/clock"
"$out/clock" restored
compile -Ifirmware/src tests/modbus/test_startup.cpp -o "$out/startup"
"$out/startup"
modbus=firmware/lib/RidenModbus/src
compile -I"$modbus" tests/modbus/test_memories.cpp "$modbus/RidenModbus.cpp" \
    "$modbus/RidenMemories.cpp" "$modbus/RidenWriteSession.cpp" "$modbus/RidenSimulator.cpp" -o "$out/memory"
"$out/memory"
compile -DRIDEN_WRITE_SETTINGS -I"$modbus" tests/modbus/test_settings.cpp "$modbus/RidenModbus.cpp" "$modbus/RidenMemories.cpp" "$modbus/RidenWriteSession.cpp" -o "$out/settings"
"$out/settings"
lab=firmware/lib/LabProtocols/src
compile -I"$modbus" -I"$lab" -Ifirmware/src tests/protocols/listener_host.cpp "$lab/LabProtocols.cpp" -o "$out/listeners"
"$out/listeners"
echo "Host OTA, network, clock and Modbus memory checks passed"

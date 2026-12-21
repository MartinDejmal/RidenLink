# Wi-Fi state-machine simulation

Runs the actual firmware/src/Network.cpp against in-memory adapters for Wi-Fi, EEPROM, LittleFS, HTTP, time and restart. All credentials are hard-coded test fixtures. No sockets or device access are used.

From the repository root, with CMake and a C++11 compiler available:

    cmake -S tests/network/sim -B build/network-sim
    cmake --build build/network-sim --config Debug
    ctest --test-dir build/network-sim -C Debug --output-on-failure

The test cases cover migration, successful candidate commit and reboot, timeout/revert, first-boot setup with rejected credentials and tokens, normal outage, damaged volume, corrupt record and failed write/rename. Each test process starts with fresh simulated hardware. Within a test, simulated reboot resets volatile firmware state while retaining the stored files and legacy EEPROM data.

The simulated WPA credential check only models whether the client is allowed onto the setup AP. The firmware's HTTP setup origin and CSRF checks are invoked directly through its registered handlers. The test does not simulate the ESP8266 radio protocol or flash wear.

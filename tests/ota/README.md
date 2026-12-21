# Web OTA tests

The host tests exercise the firmware trailer parser and the actual WebOta.cpp request hook with in-memory Arduino HTTP and Updater adapters. No sockets, real flash or signing keys are used.

From the repository root:

    cmake -S tests/ota -B build/ota-test
    cmake --build build/ota-test --config Debug
    ctest --test-dir build/ota-test -C Debug --output-on-failure

The tests cover malformed, truncated and inconsistent multipart uploads, duplicate and conflicting authentication headers, target and version markers, private/public release markers, final authorization and output checks, updater failure, and success with delayed reboot. The Updater adapter models signature-verification success and failure. Verification of real RSA signatures is exercised by the release signing tests and by ESP8266 BearSSL in the actual device build.

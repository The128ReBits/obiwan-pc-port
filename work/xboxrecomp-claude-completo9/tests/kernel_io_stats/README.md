# Read timing (RECOMP_IO_STATS)

Asset-free Windows x64 test for the read timing in `src/kernel/kernel_file.c`
([IO-SLOW] and [IO] lines, on with RECOMP_IO_STATS=1 or with RECOMP_MEDIR).

It checks that the timing is off unless asked, that xbox_NtReadFile returns the
same status, byte count and data with it on as with it off (end of file
included), and that the counters, the thread name (its Windows description)
and the ten-second summary behave as documented. It includes the file backend, as
tests/kernel_directory does, to reach the counters. No game data is required.

```powershell
cmake -S tests/kernel_io_stats -B build/kernel-io-stats -G Ninja
cmake --build build/kernel-io-stats
ctest --test-dir build/kernel-io-stats --output-on-failure
```

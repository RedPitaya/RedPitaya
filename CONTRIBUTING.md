# Contributing

## Console tools

The console tools of the board (`tools/profiles`, `tools/lease`, `tools/dio`,
`tools/rp-board-check`, `tools/rp-generate`, `tools/rp-acquire`, `tools/rp-measure`,
`tools/rp-la`, `tools/rp-spectrum`) are built on rp-cli (`rp-api/api-cli`, see its
[README](rp-api/api-cli/README.md)). The streaming client `rpsa_client` has its own option table
(`apps-tools/streaming_manager/src/rpsa_client/src/option_table.cpp`) and the same `--describe`
format. A change of such a tool follows these rules:

1. **Options only through the option table.** No hand-written `--help`, no options parsed beside
   the table: `--help`, `--describe`, the golden files and the README are made from it.
2. **`--describe` is the interface.** A new option, action, range, choice, result field, example
   or exit code shows in `tools/golden/describe`; update the golden files in the same commit
   (`golden_update`, below) and review their diff.
3. **The README of a tool is generated.** `README.md` next to the tool is `README.intro.md`
   (written by hand: what the tool does, its particulars) followed by the reference part made from
   `--describe` (actions, options, examples, exit codes, result fields). Do not edit `README.md`:
   edit the intro or the table and run `golden_update`; `cli_golden` fails while a README differs.
4. **Examples run.** An example that needs no board state the fakes cannot give (no external
   signal, no file, no network) is marked `runnableOnMock` (`runnable_on_mock` in `--describe`);
   the unit tests of the tool run every such example on its fakes with
   `rp::cli::testing::runExamples` (exit 0, one `rp-cli/1` envelope, the result as declared).
5. **Unit tests on the build host.** The body of a tool is tested with
   `rp::cli::testing::runInProcess` on fakes (`FakeHw` of `tools/rp-scope-common`, the fake
   hw-profiles of `rp-api/api-cli/tests/fakes`); a change comes with its test.
6. **Run the host checks below before a commit.** The ecosystem build runs in the ARM image: it does
   not build these tests, and there is no CI step for them.
7. The text output of the old forms stays as it was (scripts read it); check it on a board with
   `redpitaya-regress/src/sh/clicompat.sh`.

## Host checks

Run on the build host (x86, not in the ARM image), from the root of the repository. Each check has
its own build directory outside the tree (`/tmp/...` below; any path will do). GoogleTest comes
from FetchContent (needs the network); offline, add
`-DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=<a googletest checkout>` to each `cmake -S` line.

rp-cli, the library (the tests also run right after the build):

```sh
cmake -S rp-api/api-cli -B /tmp/rpcli -DBUILD_UNIT_TESTS=ON
cmake --build /tmp/rpcli -j
ctest --test-dir /tmp/rpcli        # one at a time: the tests of the FPGA loading share files
```

The same with AddressSanitizer and UBSan:

```sh
cmake -S rp-api/api-cli -B /tmp/rpcli-asan -DBUILD_UNIT_TESTS=ON -DCMAKE_BUILD_TYPE=Debug \
  "-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined
cmake --build /tmp/rpcli-asan -j
/tmp/rpcli-asan/output/rp_cli_tests
```

The unit tests of every tool (on the host only the tests are built, not the tool):

```sh
for t in profiles lease dio rp-board-check rp-generate rp-acquire rp-measure rp-la monitor spectrum rp-spectrum bode lcr led_control daisy_tool updater calib; do
  cmake -S tools/$t -B /tmp/test-$t -DBUILD_UNIT_TESTS=ON &&
  cmake --build /tmp/test-$t -j &&
  ctest --test-dir /tmp/test-$t -j8 || echo "FAILED: $t"
done
```

The golden files and the READMEs (`tools/golden`, see its [README](tools/golden/README.md)):

```sh
cmake -S tools/golden -B /tmp/golden
cmake --build /tmp/golden -j
ctest --test-dir /tmp/golden --output-on-failure     # cli_golden: describe files and READMEs
cmake --build /tmp/golden -t golden_update            # after an intended change: write them
```

`rpsa_client` is built with the streaming manager (`apps-tools/streaming_manager`); its
description is checked by `cli_golden` as well.

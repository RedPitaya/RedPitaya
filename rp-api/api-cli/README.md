# rp-cli: the common library of the console tools

`rp-cli` gives the console tools of the board (`profiles`, `acquire`, `generate`, ...) one way to
declare their options, parse the command line, print results and report errors, so that scripts and
AI agents (an MCP server) can use every tool the same way:

- `--json`: the result or the error as exactly one JSON line on stdout (the `rp-cli/1` envelope);
- the same exit codes in every tool, each error with a remedy;
- `--help` and `--version` made from the option table, so they can not drift from the code.

The text output of a tool does not change: the OS scripts and the users parse it.

| Library | What | Dependencies |
|---|---|---|
| `rp-cli-core` | `json.h`, `error.h`, `output.h`, `run.h`, `spec.h`, `parse.h`, `help.h`, `version.h` | the C++20 standard library only |
| `rp-cli-testing` | `testing.h`: run a tool body inside a unit test | `rp-cli-core` |

## Using it in a tool

CMake (the ecosystem build installs the library into `${INSTALL_DIR}`; `make librp_cli`, part of `api`):

```cmake
include_directories(${INSTALL_DIR}/include)
target_link_directories(${PROJECT_NAME} PRIVATE ${INSTALL_DIR}/lib)
target_link_libraries(${PROJECT_NAME} PRIVATE rp-cli-core ...)
# on ARM: GCC prints notes about the ABI change of GCC 7.1 for the JSON templates
add_compile_options(-Wno-psabi)
```

A tool with an option table:

```cpp
#include <cstdio>

#include "rp-cli/run.h"

int main(int argc, char** argv) {
    rp::cli::ToolSpec spec("acquire", "Capture samples from the fast ADC");
    spec.option("size").type(rp::cli::Type::UInt).unit("samples").range({1, 16384})
        .positional(0).required().help("Number of samples");
    spec.option("tr_ch").shortName('t').type(rp::cli::Type::Enum)
        .choices({"1P", "1N", "2P", "2N", "EP", "EN"}).help("Trigger source");
    spec.addStandardOptions();  // --help/-h, --version, --json, --quiet, --verbose

    return rp::cli::run(spec, argc, argv, [](const rp::cli::Values& v, rp::cli::Output& out) {
        const auto size = v.get<uint32_t>("size");
        // ... on an error: rp::cli::fail(rp::cli::Exit::Timeout, "No trigger", details, "remedy");
        if (out.isJson()) {
            out.result()["size"] = size;          // the envelope is printed by run()
        } else {
            std::fprintf(out.text(), "%u\n", size);  // the text output as before
        }
        return 0;
    });
}
```

An old tool can move step by step: `run(name, argc, argv, body)` without a table only takes
`--json`, `--quiet` and `--verbose` out of `argv` and leaves the old parsing to the body
(`tools/profiles` until its table).

## Rules for tool authors

1. **In JSON mode print nothing to stdout yourself.** stdout carries one line, the envelope; messages
   go to stderr through `out.info()`, `out.debug()`, `out.warn()`. The library does not catch a
   `printf` to stdout in JSON mode.
2. **The text mode stays as it was.** Check it against the old build with
   `redpitaya-regress/src/sh/clicompat.sh OLD NEW CASES` before and after a change.
3. **Errors are exceptions**: `rp::cli::fail(code, message, details, remedy)`. `details` is a JSON
   object with the machine-readable context (option, value, range, the failing call); `remedy` says
   what to do. Exceptions of any other type end as `E_INTERNAL`.
4. **Options only through the table.** No hand-written `--help`; the long names, units, ranges and
   choices are what `--help` (and later `--describe`) shows.
5. **Do not interpret the standard names yourself** unless you mean something else by them: a tool
   that declares its own option `json`, `quiet`, `verbose`, `help` or `version` before
   `addStandardOptions()` keeps it, and `run()` leaves it alone (`rpsa_client --json` prints JSON
   Lines events).

## Command line

- `--name value`, `--name=value`, `-x value`, `-x=value`; `-xvalue` only for options declared with
  `attachedValue()` (the old `-a1.0` of `daisy_tool`);
- Bool options: `--name`, `--name=on|off|1|0|true|false|yes|no`, `--no-name`;
- exact old forms as aliases (`-pa`, `-sdac`, `-calib`), matched before the short options; no prefix
  matching (`-pxyz` is not `-p`), no clusters (`-xo` is not `-x -o`);
- positionals: the arguments of the action first, then the positional options; `--` ends the options;
  a negative number (`-0.5`) is a value, not an option;
- `--help` and `--version` win over everything else (`acquire --help` without SIZE prints the help).

## Exit codes

| Code | Name | When |
|---|---|---|
| 0 | `OK` | |
| 1 | `E_GENERIC` | a nonzero code of old code paths in JSON mode |
| 2 | `E_PARAM` | unknown option, wrong type, missing argument, two actions |
| 3 | `E_RANGE` | a number out of the range of the option (or of the board model) |
| 4 | `E_BUSY` | the device is used by another application or process |
| 5 | `E_TIMEOUT` | the event did not happen in time |
| 6 | `E_HW` | hardware or driver error |
| 7 | `E_UNSUPPORTED` | the board model does not have the function |
| 8 | `E_INCOMPLETE` | the data is incomplete |
| 9 | `E_INTERNAL` | a mistake of the tool (also a wrong option table) |
| 10 | `E_IO` | the result could not be written (stdout closed, disk full) |
| 130 | `E_INTERRUPTED` | SIGINT or SIGTERM |

A tool closed by the reader of its stdout (`tool --json | head -c1`) gets SIGPIPE and ends without an
envelope, as any program does; the reader has gone anyway.

## The JSON envelope (`rp-cli/1`)

```json
{"schema":"rp-cli/1","tool":"profiles","ok":true,"result":{...},"warnings":[],"elapsed_s":0.012}
{"schema":"rp-cli/1","tool":"profiles","ok":false,
 "error":{"code":2,"name":"E_PARAM","message":"...","remedy":"...","details":{...}},
 "warnings":[],"elapsed_s":0.001}
```

`warnings` holds `{"message", "details"}` objects. Keys are `snake_case` with the unit as a suffix
(`rate_hz`, `full_scale_v`, `elapsed_s`).

## Tests

- The library: `cmake -S rp-api/api-cli -B build -DBUILD_UNIT_TESTS=ON` on the build host (the
  tests are not built on ARM); offline with `-DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=<googletest>`.
- A tool body: `rp::cli::testing::runInProcess(spec, {"--json", "100"}, body)` returns the exit
  code, stdout and stderr (file descriptors 1 and 2 are redirected, so old `printf` output is
  captured too).
- On a board: `redpitaya-regress/src/sh/clicompat.sh` (text mode unchanged) and a host test of the
  JSON mode (`redpitaya-regress/src/host/profilesjson.py` for `profiles`).

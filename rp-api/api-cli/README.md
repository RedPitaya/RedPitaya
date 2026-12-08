# rp-cli: the common library of the console tools

`rp-cli` gives the console tools of the board (`profiles`, `acquire`, `generate`, ...) one way to
declare their options, parse the command line, print results and report errors, so that scripts and
AI agents (an MCP server) can use every tool the same way:

- `--json`: the result or the error as exactly one JSON line on stdout (the `rp-cli/1` envelope);
- `--describe`: the machine-readable description of the tool (`rp-cli-describe/1`): actions,
  options with types, units, ranges and choices, result fields, exit codes, examples;
- the same exit codes in every tool, each error with a remedy;
- `--help` and `--version` made from the option table, so they can not drift from the code.

The text output of a tool does not change: the OS scripts and the users parse it.

| Library | What | Dependencies |
|---|---|---|
| `rp-cli-core` | `json.h`, `error.h`, `output.h`, `run.h`, `spec.h`, `parse.h`, `help.h`, `describe.h`, `result.h`, `lint.h`, `units.h`, `wait.h`, `version.h` | the C++20 standard library only |
| `rp-cli-testing` | `testing.h`: run a tool body inside a unit test | `rp-cli-core` |
| `rp-cli-files` | `files.h`: `--out`, atomic files, sending to a host over TCP, sha256, the BIN stream file and CSV | `rp-cli-core`, libcrypto (OpenSSL); `bin_lib` of `streaming_manager` (compiled in) |
| `rp-cli-stats` | `stats.h`: the summary of a capture (levels, RMS, clipping, frequency, duty, period jitter, edges) and a min/max preview | `rp-cli-core` |
| `rp-cli-board` | `board.h`: the board model, versions, ranges and choices by model, features; `fpga.h`: who holds the FPGA; `locks.h`, `lease.h`: subsystem locks and the lease of the board; `rp_codes.h`: librp and hw-profiles codes as exit codes | `rp-cli-core`; the tool links `rp-hw-profiles` |

## Using it in a tool

CMake (the ecosystem build installs the library into `${INSTALL_DIR}`; `make librp_cli`, part of `api`):

```cmake
include_directories(${INSTALL_DIR}/include)
target_link_directories(${PROJECT_NAME} PRIVATE ${INSTALL_DIR}/lib)
target_link_libraries(${PROJECT_NAME} PRIVATE rp-cli-core ...)
# on ARM: GCC prints notes about the ABI change of GCC 7.1 for the JSON templates
add_compile_options(-Wno-psabi)
```

A tool with an option table. The fields of the JSON result are declared in the table too: the
library builds the result from them and lists them in `--describe`, so the result and its
description can not drift apart.

```cpp
#include <cstdio>

#include "rp-cli/run.h"

int main(int argc, char** argv) {
    rp::cli::ToolSpec spec("acquire", "Capture samples from the fast ADC");
    spec.option("size").type(rp::cli::Type::UInt).unit("samples").range({1, 16384})
        .positional(0).required().help("Number of samples");
    spec.option("tr_ch").shortName('t').type(rp::cli::Type::Enum)
        .choices({"1P", "1N", "2P", "2N", "EP", "EN"}).help("Trigger source");
    const rp::cli::FieldRef taken = spec.field("size", rp::cli::FieldType::UInt, "Samples taken").unit("samples");
    spec.addStandardOptions();  // --help/-h, --version, --describe, --json, --quiet, --verbose

    return rp::cli::run(spec, argc, argv, [&](const rp::cli::Values& v, rp::cli::Output& out) {
        const auto size = v.get<uint32_t>("size");
        // ... on an error: rp::cli::fail(rp::cli::Exit::Timeout, "No trigger", details, "remedy");
        if (out.isJson()) {
            out.set(taken, size);                    // through the declared field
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

The rules of the whole repository for console tools (golden files, generated README, runnable
examples, host checks) are in [CONTRIBUTING.md](../../CONTRIBUTING.md); these are the ones of the
code.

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

## Values with units (`rp-cli/units.h`)

- Every `Int`/`UInt`/`Float` option takes SI prefixes, case-sensitive as in SI: `1M`, `2.5k`,
  `500m`, `100u` (or `µ`), `3n`; the option's unit may follow (`1MHz`, `500mV`). Plain numbers
  (`1000000`, `1e6`) work as before. The range is checked after the conversion; `E_RANGE` details
  carry `value` as written and `parsed`.
- `Type::Duration`: `500ms`, `10s`, `2min`, `1h`; a bare number is seconds; `inf` if
  `.allowInfinite()`. `values.get<Duration>("timeout")`; ranges and `--describe` in seconds.
- `Type::Size`: a whole number, `k`/`M`/`G` = powers of 1024 (`16k` = 16384), `KiB`/`MiB`/`GiB`.
- `Type::KeyValue`: `KEY=VALUE`, keys from `.choices()` (case-insensitive, canonical spelling),
  usually `.repeatable()`: `values.getAll<KeyValue>("set")`.
- `.requiresOption("burst")`, `.conflictsWith("freq")`: `E_PARAM` naming both forms; `--help` says
  "Needs --burst" / "Not with --freq"; `--describe` lists `requires`, `conflicts`.
- `--help` shows large and tiny bounds with SI prefixes (`[0..62.5M] (Hz)`), durations as `5s`.
- `parseSi`, `parseDuration`, `parseSize`, `formatSi`, `formatDuration` for a tool's own text.

## Waiting, signals, cleanup (`rp-cli/wait.h`)

```cpp
spec.addTimeoutOption("10s");                                   // --timeout TIME, inf allowed
out.onCleanup("stop the generator", [] { rp_GenOutDisable(RP_CH_1); });
waitUntil([] { return triggered(); }, Deadline::after(values.get<Duration>("timeout")), "the trigger");
```

- `waitUntil` polls until ready: `E_TIMEOUT` with `waiting_for`, `waited_s`, `timeout_s`, or
  `E_INTERRUPTED` on a signal. Long loops call `checkInterrupted()`.
- The first SIGINT/SIGTERM only asks the tool to stop: the stack unwinds, the cleanup actions run
  (last added first; an exception becomes a warning), the envelope carries the warnings,
  `details.cleanup` is `"done"`, the exit code 130 - also when the body ended normally after the
  signal. A second signal ends the process at once without cleanup (`"skipped"`).
- Cleanup runs before the envelope on every ending: register it, do not finish the output early.
- A file being written by `files::Sink` is removed on the second signal too.

## Data files (`rp-cli/files.h`)

Samples never go into the JSON result: a tool writes them in pieces to a file on the board or sends
them to a host; the result lists them in `files[]` (`path`, `format`, `size_bytes`, `sha256`).


```cpp
const auto outDecl = files::addOutputOptions(spec, {Format::Bin, Format::Csv});  // --out, --format, --force, --sha256
...
files::FileList list(out, outDecl);                     // "files": [] without --out
if (const auto target = files::outputTarget(values, outDecl)) {
    auto sink = files::Sink::open(*target, expectedBytes);  // every check before the capture
    files::BinWriter bin(*sink, info);                    // or files::CsvWriter
    bin.append(0, samples, count);
    list.add(sink->commit());
}
```

- `--out PATH` (no short form, `-o` is taken by `acquire`): the file is written as
  `.<name>.part.<pid>` next to it and appears only at `commit()` (fsync, rename). An error, a
  signal or a missing `commit()` removes it.
- Without `--force` an existing file is `E_PARAM`, also one that appears during the write.
  Directories are not created; a directory, a device, a missing directory: `E_PARAM`.
- Free space is checked first (`expectedBytes` + 1 MiB): `E_IO` names the mount point;
  `/opt/redpitaya` is read-only, the remedy says so. A full disk during the write: `E_IO`.
- `--out tcp://HOST:PORT` sends the same bytes to a receiver on the host; `commit()` closes the
  sending side and waits up to 10 s for the receiver to close: then it has every byte.
- `--format` comes from the extension (`.bin`, `.csv`) unless given; they must agree.
- BIN is the stream file of the streaming server (`bin_lib`, version 1): `rpsa_client -c` converts
  it, the desktop client shows it. A capture is one block per channel (longer ones split). The
  channel table carries the scale (`CHANNEL_FLAG_SCALE`: volts = counts * `voltsPerCount` +
  `offsetV`, `CHANNEL_FLAG_CALIBRATED`) and the input gain; the converter writes such channels to
  CSV in volts (`ch1_v`).
- CSV: the head is the column names with the unit suffixes of the result fields (`time_s,ch1_v`),
  9 significant digits, a dot whatever the locale.
- `--sha256` computes the hash while writing (OpenSSL libcrypto, as `sha256sum`): `files[].sha256`, the
  same as `sha256sum` of the file; null without it. Off by default: it limits the rate to 38 MB/s on
  the A9, and a copy is already checked by `size_bytes`, ssh and TCP.

## The summary of a capture (`rp-cli/stats.h`)

```cpp
const auto f = stats::declareFields(spec, "channels[]");   // the fields, in the table
const auto r = stats::summarize(stats::Signal::counts(buf, n, rateHz, voltsPerCount, offsetV, 14));
stats::write(out, f, channel, r);
```

- Two passes over the samples where they are (no copy): min, max, mean, RMS with and without the
  DC part, peak-to-peak, clipped samples (at the smallest or largest code), a preview of 200 bins
  (the min and the max of each: a single spike is kept); then the crossings.
- Crossings: the level is the middle of min..max (or `Options::levelV`), the hysteresis 10 % of
  peak-to-peak, kept inside the signal; the moment of a crossing is interpolated. The frequency is
  that of the whole periods between the first and the last rising crossing (as the desktop
  client); fewer than two: `null`. `period_jitter_s` (standard deviation of the periods) tells a
  signal (small) from noise (as large as the period). `duty_pct`: the time above the level over the
  whole periods.
- `edgesOfBit`: the edges of one line of digital words (dio, la_capture), without hysteresis.
- Speed on the A9: about 15 M samples/s; 16k samples well under 1 ms.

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

## Result fields

- `spec.field(path, type, help)` declares a field: `.unit("Hz")`, `.action("print")` (returned only by
  that action), `.nullable()` (may be null: a value that could not be read). The path is dotted names
  of lowercase letters, digits and `_`; `name[]` is an array (`slow_adc[].bits`, `values[]`).
- The tool writes through the handle: `out.set(field, value)`, `out.set(field, {index}, value)` (one
  index per `[]`), or `rp::cli::setField(json, spec.fieldAt(field), ...)` into its own object first.
- Before the envelope is printed the result is checked against the fields of the action: a value at a
  path that is not declared, a missing field, null where it is not allowed, a value of the wrong type.
  With `RP_CLI_STRICT=1` (set by `testing::runInProcess` and by the board tests) a mismatch is
  `E_INTERNAL`; in normal use it is a warning and the result still goes out.
- Bulk data (samples, LA captures) never goes into the result: it is written to a file or a socket in
  chunks; the result has the summary and where the data went (see `tasks/cli/dataflow.md`).

## --describe and the schemas

`--describe` prints one JSON line (no envelope, also with `--json`) made from the table: the
options, the actions, the declared result fields, `example(...)` for typical command lines and `exitCodes({...})` for the codes the tool itself
returns (the library adds 0, 1, 2, 3, 9, 10, 130). A deprecated option or action
(`.deprecated({"since", "replacement", "note"})`) still works and adds a warning.

The formats are fixed by JSON Schemas (draft 2020-12) in `schema/`:

| File | What |
|---|---|
| `envelope.schema.json` | the `--json` line (`rp-cli/1`): the code/name pairs of the errors, `result` xor `error` |
| `describe.schema.json` | the `--describe` line (`rp-cli-describe/1`) |
| `validate.py SCHEMA [FILE|-]` | checks JSON lines against a schema; needs the Python package `jsonschema` (in the board image and on the boards); exit 77 without it |

Adding a key keeps the version of a schema; removing a key or changing its meaning makes the next
version (`rp-cli/2`, `rp-cli-describe/2`).

## The board model (`rp-cli-board`)

Ranges that depend on the board model come from its hardware profile, never from the FPGA, so
`--help` and `--describe` do not need a loaded bitstream:

```cpp
namespace board = rp::cli::board;
const auto ctx = board::Context::fromBoard();  // never throws; unavailable if the model can not be read
ToolSpec spec("generate", "Generate a signal");
board::applyModel(spec, ctx);                   // --help names the model, --describe fills "model"
spec.option("freq").type(Type::Float).unit("Hz").range(board::genFrequency(ctx));
spec.option("channel").type(Type::Enum).choices(board::dacChannels(ctx));
...
board::requireFeature(ctx, board::Feature::Dac);              // E_UNSUPPORTED naming the model
board::requireAmplitudeAndOffset(ctx, ch, amp, offset, load50);  // depends on two options: in the body
RP_CLI_TRY(rp_GenAmp(RP_CH_1, amp));                          // librp code -> exit code, details
```

- Every range follows the check of librp (`genFrequency`: `[0, DAC rate / 2]` as
  `gen_setFrequency`), so the parser rejects what librp would reject; the exceptions are below.
- Model not known: a range function gives `nullopt` (the parser does not check, librp still does),
  a choices function the widest list; `run()` adds a warning, `--describe` has `"model": null`.
- A range that depends on other options (the amplitude on the load) is checked in the body with
  `requireInRange(option, value, range, why)`: the same E_RANGE error as the parser gives.
- A default must fit the range of every model (or come from the context too): `validate()` takes
  a default out of range for a broken table, E_INTERNAL on that model only. The golden
  `--describe` of all models (iteration 07) runs `validate()` for each of them.
- Some ranges are narrower than librp by design: `genAmplitude` has no negative values (librp takes
  |A|, the old `generate` rejected them), and the parser compares in double while librp truncates
  to 1e-5 V; `adcInputRange` and `slowDacRange` are where librp clamps instead of failing.
- `Context::fromFacts(BoardFacts)` gives a model without a board (unit tests);
  `Context::forModel(id)` the profile of any model through `rp_HPSetModelOverride` of hw-profiles
  (golden files; cleared before it returns). `factsJson(facts)` gives the facts as JSON.
- `rp_codes.h`: the codes of `rp.h` and `rp_hw-profiles.h` with their exit code, message and remedy;
  details `{"call", "rp_code", "rp_name"}` (`hp_code`, `hp_name`).

## Who holds the FPGA (`rp-cli/fpga.h`)

librp does not check the loaded image: a tool that drives the FPGA calls, before its first
register access,

```cpp
board::requireFpga("v0.94", "acquire", &out);   // E_BUSY naming the holder, or returns
```

It reads `/tmp/loaded_fpga.inf`, the overlay status, the listening ports (`/proc/net/tcp*`: 9002
a web application, 5000 SCPI, 18900-18903 streaming) and `/run/redpitaya/web_app` (the
application bazaar started, for its name): about 3 ms on a board. Holders in order: a web
application (any, also the main page), the SCPI and streaming servers, then the image (another
one or none). `E_BUSY` carries the first in `message`/`remedy` and all in `details.holders`. A
custom image made from the needed one (`v0.94_custom`) passes with a warning. Declare
`exitCodes({Exit::Busy})` in the table. `readFpgaState()` and `fpgaStateJson()` give the same for a
status report.

## Subsystem locks and the lease (`rp-cli/locks.h`, `rp-cli/lease.h`)

```cpp
const auto lock = board::SubsystemLock::take("fast_dac", "generate");   // E_BUSY naming the other tool
```

- Subsystems: `fast_adc`, `fast_dac`, `dio`, `slow_analog`, `la`, and `board` for a reset or an
  FPGA load (it excludes all others). `flock` on `/run/redpitaya/lock/<name>.lock`: the kernel drops
  a lock on any exit; the taker writes its pid, tool, time and command line for the message.
  `lockHolders()` reads `/proc/locks` and takes nothing.
- The lease: `/run/redpitaya/lease` (0644) and `lease.token` (0600). The owner gets the token from
  `lease --take` and passes it in `RP_LEASE_TOKEN`; `requireFpga` gives E_BUSY under another
  owner's active lease. The `lease` tool (`tools/lease`) takes, renews, releases, shows and breaks
  it.
- An action with `noOptions()` takes only the standard options (`--describe`: `"options": []`).

## Golden files and naming rules

`tools/golden` keeps the `--describe` of every tool for every model and the facts of every model;
`ctest` there fails on any difference, on a table that `validate()` rejects for some model, and on
a name that breaks the rules of `rp-cli/lint.h`:

- option, action and argument names in snake_case (the command-line forms are free);
- a result field with a unit ends with the suffix of the unit: `rate_hz` (Hz), `full_scale_v` (V),
  `bits` (bit), `size_samples` (samples); a new unit needs a line in `src/lint.cpp`.

The table of a tool lives in its own source that needs no librp, so the golden files are made on
the build host. See `tools/golden/README.md`.

`renderMarkdown(describe, intro)` (`rp-cli/help.h`) makes a README from a description: the intro
written by hand, then actions, options by group, the standard options, examples, exit codes and
result fields. It needs only the JSON class, so the description of `rpsa_client` renders the same
way; `tools/golden` keeps `README.md` of every tool up to date with it.

## Tests

- The library: `cmake -S rp-api/api-cli -B build -DBUILD_UNIT_TESTS=ON` on the build host (the
  tests are not built on ARM); offline with `-DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=<googletest>`.
  `tests/fakes/hw_profiles_fake.cpp` stands in for hw-profiles (a 125-14 v1.1, getters can be made
  to fail); the tests of `profiles` use it too.
- A tool body: `rp::cli::testing::runInProcess(spec, {"--json", "100"}, body)` returns the exit
  code, stdout and stderr (file descriptors 1 and 2 are redirected, so old `printf` output is
  captured too).
- The schemas: `ctest -R schema` runs `rp_cli_samples` (descriptions and every kind of envelope)
  through `validate.py`; skipped where `jsonschema` is missing. In the board image:
  `rp_cli_samples envelopes | python3 schema/validate.py schema/envelope.schema.json -`.
  `testing::checkDescribe(json)` is a dependency-free structure check for unit tests.
- The examples: `testing::runExamples(spec, body)` runs every example marked `runnableOnMock`
  (with `--json` added) through `runInProcess` and returns a problem per example that does not end
  with exit 0 and one `rp-cli/1` envelope; the unit tests of a tool call it with the body on its
  fakes.
- On a board: `redpitaya-regress/src/sh/clicompat.sh` (text mode unchanged) and a host test of the
  JSON mode (`redpitaya-regress/src/host/profilesjson.py` for `profiles`, which also checks every
  JSON line and `--describe` against the schemas on the board).

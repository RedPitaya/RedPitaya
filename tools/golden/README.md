# Golden files of the console tools

`describe/` keeps the `--describe` of every console tool on rp-cli and the facts of every board
model. Any change of an option, a range, a choice or a result field, and any change of a board
profile in hw-profiles, shows up as a diff of these files and needs an intended update.

| File | What |
|---|---|
| `describe/board_models.json` | the facts of all 34 models (`rp::cli::board::factsJson`) |
| `describe/<tool>.json` | a tool whose table does not depend on the model (`profiles`) |
| `describe/<tool>/<STEM_...>.json` | a tool that calls `applyModel`: one file per model |
| `describe/rpsa_client.json` | the streaming client: its own table (`option_table.cpp`), no model |

The `README.md` of every tool is checked and written as well: `README.intro.md` next to it
(written by hand) followed by `rp::cli::renderMarkdown` of its description (of `STEM_125_14_v1_1`
for a tool with one file per model). The directory of the README is the third column of
`tools.cpp`, relative to the root of the repository.

`version` and `revision` are empty in the files, so a new build does not change them.

## Use

On the build host (not in the ARM image; hw-profiles is compiled from its sources, librp is not
used):

```sh
cmake -S tools/golden -B build-golden
cmake --build build-golden
ctest --test-dir build-golden                     # cli_golden: compare; fails on a difference
cmake --build build-golden -t golden_update       # write the files and READMEs after an intended change
build-golden/cli_describe_all --print profiles    # one description; a model: ... STEM_250_12_v1_2
```

Besides the comparison, `cli_golden` fails on:

- a table that `validate()` rejects for some model: e.g. a default out of the range of one model,
  which would stop the tool with E_INTERNAL on that model only;
- a name that breaks the naming rules (`rp-cli/lint.h`): snake_case names, the unit as the suffix
  of a result field (`rate_hz` for Hz);
- an example of a table that the table itself rejects (`checkExamples`);
- a model the override of hw-profiles (`rp_HPSetModelOverride`) does not give;
- a tool whose description differs between models but does not call `applyModel`;
- a README that differs from the generated one, or a missing `README.intro.md`.

## Adding a tool

1. Put the option table into its own source (`<tool>_spec.cpp`) that needs only rp-cli-core,
   rp-cli-board and hw-profiles: no librp, no registers. The tool's `main` uses the same function.
2. Add a line to `tools.cpp` (with the directory of its README) and the source to `CMakeLists.txt`.
3. Write `README.intro.md` in that directory: what the tool does, its particulars.
4. `cmake --build build-golden -t golden_update`, review the new files and the README, commit them.

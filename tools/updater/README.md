# updater

Lists, downloads and installs the ecosystem of the board: the archives downloaded to
`/home/redpitaya/ecosystems`, the nightly and production builds on downloads.redpitaya.com, the
installed version. The updater web application runs it in its websocket mode (`-w`, the
`redpitaya_updater` service). Built on rp-cli: `--json`, `--describe`, exit codes.

- The option table parses the whole command line: separate options only (`-e -v`, not `-ve`;
  `-n 902`, not `-n902`). The separate old forms (`-e`, `-n 902`, `-i 902`, `-l`, `-r`, `-p`, `-w`)
  print the same text as before and keep their old exit codes (255 on an error).
- `-v`/`--progress` shows the progress of a download, an unzip and an install (the old `-v`).
  `--verbose` is the standard one of rp-cli.
- With `--json` every action but `-w` (a service) gives one JSON line; `--current` is the default.
  Download, install and `-e` change the board (Destructive); install and `-e` need a reboot
  (`reboot_required`). An unreachable server or a failed download is `E_IO`.
- `-p` and `-t` need the login of the production server: `-a USER:PASSWORD`, else the two lines of
  `/opt/redpitaya/prod_cred.txt`. The password is never printed.

## Actions

| Action | What |
|---|---|
| `--current` (default) | Show the installed ecosystem (version, build, commit) and the OS version |
| `-l --list` | List the ecosystems downloaded to the board (/home/redpitaya/ecosystems) and check them |
| `-r --list_nb` | List the nightly builds on the server (needs the network) |
| `-p --list_prod` | List the production builds on the server (needs the network and a login) |
| `-m --md5` | Print the md5 of the files |
| `-d --download` | Download a file to /home/redpitaya/ecosystems |
| `-n --download_nb` | Download a nightly build by its number or file name |
| `-t --download_prod` | Download a production build by its number or file name |
| `-i --install` | Install a downloaded ecosystem on the SD card; stops nginx, needs a reboot |
| `-e --last` | Download the newest nightly build (if not there yet) and install it; needs a reboot |
| `-w --webcontrol` | Websocket control mode on port 9092 for the updater web application (a service; no JSON form) |

## Options


**Other**

| Option | Value | What |
|---|---|---|
| `-v, --progress` | flag | Show the progress of a download, an unzip and an install (the old -v) |
| `-s, --short_progress, --short_verbose` | flag | With -v: redraw the progress only every 5 % |
| `-a, --auth` | string | Login of the production server (-p, -t); default: the two lines of /opt/redpitaya/prod_cred.txt |

Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
updater --current --json
```
The installed ecosystem and OS version

```
updater -l --json
```
The ecosystems downloaded to the board, with their size and check

```
updater -r --json
```
The nightly builds on the server; latest is the one -e would install

```
updater -p -a USER:PASSWORD --json
```
The production builds on the server

```
updater -m /opt/redpitaya/version.txt --json
```
The md5 of a file

```
updater -e -v
```
Download and install the newest nightly build with progress (was -ve); then reboot

```
updater -i 902 --json
```
Install the downloaded build 902; the result says a reboot is needed

```
updater -n 902 -v
```
Download nightly build 902 to /home/redpitaya/ecosystems

```
updater -i 902 -v
```
Install the downloaded build 902; then reboot

## Exit codes

| Code | Name | What to do |
|---|---|---|
| 0 | OK |  |
| 1 | E_GENERIC | See the error message. |
| 2 | E_PARAM | Check the options: run the tool with --help or --describe. |
| 3 | E_RANGE | The value is out of range for this board model: see details.range. |
| 9 | E_INTERNAL | Internal error of the tool: report it to the developers. |
| 10 | E_IO | The output could not be written: check that stdout is open and the disk is not full. |
| 130 | E_INTERRUPTED | Interrupted by a signal. |

With `--json` the result is one JSON envelope (`schema` `rp-cli/1`); its fields are listed by `--describe` (`result_fields`).

## Result

| Field | Type | Unit | Action | What |
|---|---|---|---|---|
| `directory` | string |  | list | Where the downloaded ecosystems are kept |
| `ecosystems[].name` | string |  | list | File name of the ecosystem archive |
| `ecosystems[].version` | string or null |  | list | Version from the file name ("2.07"); null: not in the usual form |
| `ecosystems[].build` | uint or null |  | list | Build number from the file name; null: not in the usual form |
| `ecosystems[].commit` | string or null |  | list | Commit from the file name; null: not in the usual form |
| `ecosystems[].size_bytes` | uint or null | B | list | Size of the archive; null: could not be read |
| `ecosystems[].valid` | bool |  | list | The archive is complete: md5.txt matches boot.bin, u-boot.scr and uImage ([OK] of the text form) |
| `server` | string |  | list_nb | The folder on the server that was listed |
| `builds[].name` | string |  | list_nb | File name of the ecosystem archive, oldest first |
| `builds[].version` | string or null |  | list_nb | Version from the file name; null: not in the usual form |
| `builds[].build` | uint or null |  | list_nb | Build number from the file name; null: not in the usual form |
| `builds[].commit` | string or null |  | list_nb | Commit from the file name; null: not in the usual form |
| `builds[].url` | string |  | list_nb | Where to download it |
| `latest` | string or null |  | list_nb | The newest one (the last of the list; -e installs it for the nightly builds); null: none |
| `server` | string |  | list_prod | The folder on the server that was listed |
| `builds[].name` | string |  | list_prod | File name of the ecosystem archive, oldest first |
| `builds[].version` | string or null |  | list_prod | Version from the file name; null: not in the usual form |
| `builds[].build` | uint or null |  | list_prod | Build number from the file name; null: not in the usual form |
| `builds[].commit` | string or null |  | list_prod | Commit from the file name; null: not in the usual form |
| `builds[].url` | string |  | list_prod | Where to download it |
| `latest` | string or null |  | list_prod | The newest one (the last of the list; -e installs it for the nightly builds); null: none |
| `files[].path` | string |  | md5 | The file as given |
| `files[].md5` | string or null |  | md5 | Its md5; null: could not be read |
| `file` | string |  | download | File name of the ecosystem archive |
| `path` | string |  | download | Where it is on the board |
| `size_bytes` | uint or null | B | download | Its size; null: could not be read |
| `valid` | bool |  | download | The archive is complete (md5.txt matches) |
| `downloaded` | bool |  | download | Downloaded now (false: -e found it there already) |
| `file` | string |  | download_nb | File name of the ecosystem archive |
| `path` | string |  | download_nb | Where it is on the board |
| `size_bytes` | uint or null | B | download_nb | Its size; null: could not be read |
| `valid` | bool |  | download_nb | The archive is complete (md5.txt matches) |
| `downloaded` | bool |  | download_nb | Downloaded now (false: -e found it there already) |
| `file` | string |  | download_prod | File name of the ecosystem archive |
| `path` | string |  | download_prod | Where it is on the board |
| `size_bytes` | uint or null | B | download_prod | Its size; null: could not be read |
| `valid` | bool |  | download_prod | The archive is complete (md5.txt matches) |
| `downloaded` | bool |  | download_prod | Downloaded now (false: -e found it there already) |
| `file` | string |  | last | File name of the ecosystem archive |
| `path` | string |  | last | Where it is on the board |
| `size_bytes` | uint or null | B | last | Its size; null: could not be read |
| `valid` | bool |  | last | The archive is complete (md5.txt matches) |
| `downloaded` | bool |  | last | Downloaded now (false: -e found it there already) |
| `installed` | string |  | install | The ecosystem archive that was installed |
| `reboot_required` | bool |  | install | The board must be rebooted to use it |
| `os_matches` | bool or null |  | install | The name of the archive has the OS version of /root/.version (else the old warning) |
| `installed` | string |  | last | The ecosystem archive that was installed |
| `reboot_required` | bool |  | last | The board must be rebooted to use it |
| `os_matches` | bool or null |  | last | The name of the archive has the OS version of /root/.version (else the old warning) |
| `version` | string or null |  | current | "Version:" of /opt/redpitaya/version.txt; null: not found |
| `build` | uint or null |  | current | "Build:" of /opt/redpitaya/version.txt; null: not found or not a number |
| `commit` | string or null |  | current | "Commit:" of /opt/redpitaya/version.txt; null: not found |
| `os` | string or null |  | current | Version of the OS image (first line of /root/.version); null: not found |

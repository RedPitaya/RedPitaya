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

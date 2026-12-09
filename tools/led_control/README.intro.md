# led_control

The system LEDs of the board from the console: MMC (LED8, yellow, SD card activity), HB (LED9,
red, heartbeat) and ETH (the LEDs of the Ethernet connector). Every model has the same three; the
user LEDs LED0..LED7 are set with `dio`.

- The old form (`-y`, `-r`, `-e` with `=On`/`=Off`, `-z`, `-f`) works as before, by the old code:
  the OS, the web server and the production scripts use it. An argument that starts with `--`
  selects the named form, built on rp-cli (`--json`, `--describe`, exit codes).
- An LED that is off stays dark until it is turned on again or the board reboots.
- On a board with the E3 extension module connected, turning HB off reboots the board (the module
  resets it when the heartbeat stops): `--set HB=off` is refused there without `--force`.
- `--set` ends with E_BUSY while another owner's lease or the `dio` lock is held; reading is never
  stopped.

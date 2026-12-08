# dio

The digital pins (DIO*_P, DIO*_N), the LEDs and the slow analog inputs and outputs (AIN, AOUT)
from the console: read, set, pulse, wait for a level, watch the changes. Built on rp-cli
(`--json`, `--describe`, exit codes) and librp.

- Names as in SCPI: `DIO0_P`, `DIO3_N`, `LED5` (any case), `AIN0`, `AOUT1`. DIO0_P is also the
  external trigger input of the acquisition.
- The pins keep their state after dio ends; `--reset` makes every digital pin an input and turns
  every LED off.
- `--pulse`, `--wait` and `--watch` time in software: about 0.1-1 ms.
- It takes the `dio` lock (`slow_analog` for `--ain`/`--aout`) and ends with E_BUSY while a web
  application, the SCPI server, the streaming server, the logic analyzer or another lease holds
  the board.

# rp-la

The logic analyzer from the console: 8 lines DIN0..DIN7 (DIO0_P..DIO7_P), a trigger, a summary of
every line, the capture as a file, the protocol decoders of librp-la (UART, SPI, I2C, CAN). Built
on rp-cli (`--json`, `--describe`, exit codes, `--out`) and librp-la; no web application needed.

- It needs the FPGA image `logic`. With another image E_BUSY says what to do; `--load-fpga` loads
  `logic` when nothing holds the board (no web application, SCPI or streaming server, lease, tool)
  and leaves it loaded; `--restore-fpga` loads v0.94 again for the other tools. librp-la and the
  devicetree of `logic` must be of the same build (the DMA through `/dev/rp_resmem`).
- The sample rate is the FPGA clock (125 MHz; 122.88 MHz on the SDRlab, 250 MHz on the 250-12)
  divided by a whole decimation 1..1024; `--rate` takes the nearest one (a warning when it differs).
- Trigger: `--trigger LINE=rising|falling|both|high|low`, repeatable; levels on any lines AND an edge
  on one line. Without `--trigger` the capture starts at once (a software trigger). The FPGA keeps
  `pre + 1` samples before an edge: `trigger_index` is the first sample at the new level, time 0 of
  the files and of the result.
- `--timeout` is the wait for the trigger (E_TIMEOUT); the samples of the capture come on top. A
  capture ended early (timeout, a signal) is ended by a software trigger, and the FPGA then still
  writes the `--post` samples: at a low rate with a large `--post` that takes post / rate.
- Files: `rle` (the words of the FPGA as la_pro keeps them: a byte count - 1, a byte of the lines),
  `vcd` (PulseView, GTKWave; a `trigger` wire marks the trigger), `csv` (one row per change).
  `--decoded-out` writes every decoded item as CSV; the result has the first 20 of each decoder.
- `--decode-file` runs the decoders on an rle file without the board (`--rate` of the capture).
- The DMA ring is the reserved memory (32 MB on the bench boards): a signal that changes at every
  sample fills it with 16 M samples; a quiet signal takes a word per 256 samples.
- It takes the `la` lock.

Decoders and their keys (`--decode TYPE:KEY=VALUE,...`; the values shown are the defaults, LINE is DIN0..DIN7):

    uart:rx=LINE,tx=LINE,baud=9600,bits=5|6|7|8|9,parity=none|even|odd|zero|one,stop=0|0.5|1|1.5|2,order=lsb|msb,invert=no|yes
    spi:clk=LINE,mosi=LINE,miso=LINE,cs=LINE,cpol=0,cpha=0,bits=8,cs_active=low|high,order=msb|lsb,invert=no|yes
    i2c:scl=LINE,sda=LINE,address=shifted|unshifted,invert=no|yes
    can:rx=LINE,bitrate=1000000,fd_bitrate=2000000,sample_point=87.5,invert=no|yes

# Firmware

Firmware for the ESP-07 (ESP8266) on the interface board. It decodes the wallbox's pulse train,
shows the selection on the OLED and sends it over WiFi to the [jukebox server](../server).

Built with [PlatformIO](https://platformio.org) and the Arduino framework.

## What it does

1. **On power-up** it shows "Connecting to WiFi...", then the board's IP address for 2 seconds.
2. **While idle** the screen keeps showing the IP address, or the last selection. A WiFi signal
   icon sits in the corner (an X if WiFi was down). If WiFi drops it goes back to "Connecting to
   WiFi..." and reconnects by itself.
3. **During a selection** it shows the running pulse counts as `X | Y` (before and after the gap),
   starting from `0 | 0`.
4. **When the selection ends** it shows the decoded selection, e.g. `B7`, and sends `play:B7` to
   the jukebox server, signed with a key shared with the server.

It also accepts firmware updates over WiFi (ArduinoOTA, password protected), so the wallbox doesn't
need opening to update it.

## How the decoding works

The wallbox signal arrives on **GPIO14**, which reads LOW while a wallbox contact is closed.

- **An interrupt** records the time and level of every change on the pin into a 512-entry buffer.
  `loop()` decodes from that buffer using the recorded times, so a slow screen update or network
  call can't skew the pulse timing. Selections made during a slow call are decoded afterwards.
- **Debounce:** a level only counts once it has held for 5 ms. This removes contact bounce, the
  short dropouts at each mains zero-crossing (if C5 isn't fitted) and chatter on the slow edges
  (if it is). It has to stay below about 9 ms, which is how long the pin stays LOW between dropouts
  when C5 isn't fitted.
- **The gap:** a space (contact open) of at least 250 ms before a pulse.
- **The end of a selection:** the contact open for at least 1 s. It has to be open, not just
  unchanged, because on A, C, E, G and J selections the contact stays closed for about 1.45 s
  just before the gap.
- **A selection only starts after at least 1 s of quiet.** Pulses that start part-way through a
  selection, e.g. one made while the board was connecting to WiFi, are ignored until it ends.
- **A pulse train with no gap**, such as the single pulse when a coin goes in, plays nothing.
- **If the buffer ever overflows**, the selection in progress is dropped rather than risk playing
  the wrong track.

The letter and number maths are the same as the
[original Raspberry Pi decoder](https://github.com/phil-lavin/raspberry-pi-seeburg-wallbox). See
[the top-level README](../README.md#the-pulse-train) for the pulse train itself.

## Setting up

1. Install [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html)
   (`pio`), or the PlatformIO extension for VS Code.
2. Copy `secrets.example.ini` to `secrets.ini` and fill it in. `secrets.ini` is git-ignored.

   | Setting | What it is |
   |---|---|
   | `wifi_ssid`, `wifi_user`, `wifi_password` | Your WiFi network. The firmware uses WPA2-Enterprise, with a username and password. The username is also sent as the identity. |
   | `wifi_mac` | Optional MAC address for the board, e.g. to match a DHCP reservation. Leave blank to use the chip's own. |
   | `ota_password` | Password for updates over WiFi. |
   | `board_host` | The board's IP address, for updates over WiFi and `make ping`. Give the board a fixed address (a DHCP reservation) so this doesn't change. |
   | `jukebox_host` | The address of the jukebox server. Also used by `make logs` and `make restart-server`, which connect to it over ssh. |
   | `jukebox_key` | The key the board signs its commands with. It must match the server's `config/hmac.key` (see [the server's README](../server#authentication)). Make one with `openssl rand -hex 32`. |
   | `jukebox_key` | The key the board signs its commands with. It must match the server's `config/hmac.key` (see [the server's README](../server#authentication)). Make one with `openssl rand -hex 32`. |

The build fails with `No section: 'secrets'` if `secrets.ini` is missing.

## Building and flashing

The `Makefile` wraps the common jobs. Run `make` on its own for this list.

| Command | What it does |
|---|---|
| `make test` | Runs the decoder tests (see below) |
| `make build` | Builds the firmware |
| `make flash` | Runs the tests, then flashes over WiFi to `board_host`. Doesn't flash if a test fails. |
| `make flash-serial` | Runs the tests, then flashes over a USB serial adapter. Add `PORT=/dev/cu.usbserial-XXXX` to choose the port. |
| `make ping` | Checks the board is on the network |
| `make logs` | Follows the jukebox server's log over ssh: every selection received, every track played and any errors |
| `make restart-server` | Restarts the jukebox server over ssh (asks for your sudo password) |
| `make clean-dots` | Deletes macOS `._` files, which break the build on non-APFS drives. The build and flash commands do this first. |
| `make clean` | Deletes the build output |

### The first flash, over serial

A new board has to be flashed once over a 3.3 V USB serial adapter. After that, `make flash`
updates it over WiFi.

1. Connect the adapter to the debug header **J3**: GND to GND, the adapter's RX to **TX** and its
   TX to **RX**. Don't connect the adapter's power pin.
2. Power the board, either from the wallbox or with 12 V DC on the J3 pin marked **12v**.
3. Put the jumper on **J2** across **Com** and **Flash**, then press **Reset**.
4. Run `make flash-serial`.
5. Move the jumper to **Com** and **Boot**, then press **Reset**.

## Tests

`make test` (or `sh tools/decode_check/run.sh`) compiles the real `src/main.cpp` on your computer,
with stand-ins for the Arduino, WiFi, display and network calls, and runs it against simulated
wallbox signals with simulated time. It needs only a C++17 compiler. Every scenario runs twice:
once exactly as shipped, and once with the diagnostics on (see below).

Where a scenario plays selections, it checks every result against the original Raspberry Pi
decoding maths. The scenarios cover:

- **The mapping:** the 100 pulse combinations give exactly A1 to K0, with no I and no duplicates.
- **Signal types:** with C5 fitted, with C5 plus chatter on the rising edge, contact bounce,
  without C5 (mains dropouts during each pulse), and interrupts that fire without the level
  changing. Each runs all 100 selections.
- **Mechanism speed:** faster and slower than nominal, with and without C5.
- **The long hold before the gap** on A, C, E, G and J selections, on all 100 selections, and holds
  from 0.3 s to 9 s.
- **Blocking:** a slow display, the next selection starting during a 2 s server call, and several
  whole selections arriving during one 8 s call.
- **Buffer overflow:** a wrong track is never played, and the next selection still works.
- **Timers:** the `millis()` rollover after 49 days, and long idle periods.
- **Network:** selections made while connecting to WiFi, or reconnecting after a drop, are
  ignored, and noise while idle plays nothing.
- **A stuck contact** plays nothing, and selections afterwards still work.
- **Real selections:** 21 selections recorded from this wallbox (`tools/decode_check/captures.h`),
  covering every letter at least twice and every pulse count before the gap. Each is played back with its
  exact recorded timings, singly and back to back, and the decoder's step-by-step trace is compared
  with the trace the real board reported at the time.

## Diagnostics

Build with `DEBUG_PULSES` set to 1 (at the top of `src/main.cpp`) and, after each burst of activity
on the pin, the board sends the jukebox server every raw edge it saw and what the decoder made of
it. The server logs these as `Received command: debug:...` lines (and replies "Unknown command",
which is harmless). The recordings in `captures.h` came from these reports.

## Files

| File | What it is |
|---|---|
| `src/main.cpp` | The interrupt, the pulse decoder and the main state machine |
| `src/wifi.cpp` | WPA2-Enterprise WiFi, signal strength and over-the-air updates |
| `src/api.cpp` | Sends selections (and diagnostics) to the jukebox server: one TCP connection to port 8080 per line, signed with HMAC-SHA256 over the nonce the server sends first, 5 s timeout |
| `src/oled.cpp` | The 0.42" 72 x 40 OLED (SSD1306-compatible, I2C on GPIO4 SDA and GPIO5 SCL) |
| `platformio.ini` | Build settings. `esp07` flashes over serial, `esp07_ota` over WiFi. Uses the 1 MB flash layout with no file system, which leaves room for updates over WiFi. |
| `secrets.example.ini` | Template for `secrets.ini` |
| `Makefile` | The commands above |
| `tools/decode_check/` | The test suite: `sim.cpp` (simulator and scenarios), `captures.h` (recorded selections), `stub/` (stand-ins for the hardware libraries) and `run.sh` |

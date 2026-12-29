# Interface board

KiCad 9 project for the board (v4) that goes inside the wallbox. It runs from the wallbox's 25 V AC
supply, isolates the wallbox's pulse signal with an opto-coupler, and carries the ESP-07 (ESP8266)
module and a small OLED. The board is 55 x 44 mm, two layers.

| Top | Bottom |
|---|---|
| ![Top of the board](images/pcb-top.png) | ![Bottom of the board](images/pcb-bottom.png) |

![3D view](images/pcb-3d.png)

The top and bottom images are rendered from the Gerber files with
[tracespace](https://github.com/tracespace/tracespace). The 3D view is KiCad's own render.

### In the wallbox

The board in its printed box, mounted inside the wallbox. The display is showing the board's IP
address after connecting to WiFi (blurred here).

![The board fitted in the wallbox](images/pcb-in-wallbox.jpg)

A selection being made. The arm sweeps the contacts, the display counts the pulses, then shows the
decoded selection, G3. Click the picture to watch the video (16 seconds).

[![Video of a selection being decoded](video/selection.jpg)](video/selection.mp4)

## Earthing

**Read this before connecting the board.** Board GND is tied directly to the wallbox's **N**
terminal (by net tie NT1). N must be the wire of the 25 V AC supply that is bonded to the wallbox
chassis and earth. With a meter, check that N reads close to 0 ohms to the chassis before you
connect anything.

That way, everything at board GND, including the antenna connector and a USB serial adapter's
GND, is at chassis potential, and touching the case does no harm. If N were the other wire, board
GND would sit at 25 V AC relative to the case.

## The circuit

The schematic is in `wallbox-wifi-controller.kicad_sch`, with a PDF copy in
[`schematic.pdf`](schematic.pdf).

- **Connections to the wallbox (J1):** **S** is the wallbox's pulse signal, **L** and **N** are its
  25 V AC supply.
- **Protection:** F1 (1 A time-lag fuse) in L, then D3 (SMBJ58CA, a bidirectional TVS diode) across
  the supply to clamp spikes.
- **Power:** D1 (S1M) half-wave rectifies the 25 V AC to about 35 V DC, smoothed by C1. L1 and C2
  filter it, and REG1 (XP Power SRH05S3V3, a 3.3 V switching regulator module) powers the ESP-07
  and the display. C3, C4 and C7 decouple the 3.3 V rail.
- **Pulse sensing:** when a wallbox contact closes, the 25 V AC appears between L and S. D2 (a
  bridge rectifier) and R1 drive the LED of U2 (4N35 opto-coupler) at about 10 mA. U2's transistor
  then pulls GPIO14 LOW through R7. R6 pulls GPIO14 up when the contact is open. C5 (1 uF) filters
  out the mains zero-crossing dropouts and contact bounce. The firmware works without C5, but with
  more margin with it.
- **ESP-07 (U3):** pull-ups on EN (R3), RST (R2), GPIO0 (R4) and GPIO2 (R8), and a pull-down on
  GPIO15 (R5), so it boots from flash. C6 and SW1 are the reset circuit.
- **Boot / flash header (J2):** a jumper across **Com** and **Flash** pulls GPIO0 to GND, so the
  ESP-07 starts in flash mode at the next reset. Across **Com** and **Boot** (which is not
  connected) it boots normally.
- **Debug header (J3):** GND, GND, RX, TX and **12v**. The 12v pin is the rectified supply before
  the regulator: feed 12 V DC in here to run the board on the bench without the wallbox. With the
  wallbox connected it carries about 35 V DC, so never connect anything else to it.
- **Display (DISP1):** a 0.42" 72 x 40 I2C OLED on GPIO4 (SDA) and GPIO5 (SCL).

## Parts list

| Ref | Part | Footprint |
|---|---|---|
| C1, C2 | 220 uF 63 V electrolytic | Radial, 10 mm, 5 mm pitch |
| C3, C6 | 100 nF ceramic | 1206 |
| C4 | 10 uF ceramic | Disc, 2.5 mm pitch |
| C5 | 1 uF 50 V X7R ceramic (Samsung CL31B105KBHNNNE) | 1206 |
| C7 | 47 uF 16 V electrolytic | Radial, 5 mm, 2.5 mm pitch |
| D1 | S1M rectifier diode | SMA |
| D2 | DF10M bridge rectifier | DIP-4 |
| D3 | SMBJ58CA bidirectional TVS diode | SMB |
| DISP1 | 0.42" 72 x 40 I2C OLED (SSD1306-compatible) | 4-pin header |
| F1 | 1 A time-lag fuse | 6125 SMD |
| J1 | JST XH 3-pin (B3B-XH-A) | Vertical |
| J2 | 3-pin header and jumper | 2.0 mm pitch |
| J3 | 5-pin header | 2.54 mm pitch |
| L1 | 12 uH inductor | Radial, 7 mm, 3 mm pitch |
| R1 | 2.2 k 1 W | 2512 |
| R2 to R6, R8 | 10 k | 1206 |
| R7 | 1 k | 1206 |
| REG1 | XP Power SRH05S3V3 (3.3 V switching regulator) | SIP-3 |
| SW1 | 6 mm tactile switch (reset) | THT |
| U2 | 4N35 opto-coupler | DIP-6 |
| U3 | ESP-07 (ESP8266) module | 2 x 8 headers, 2.0 mm pitch |

## Ordering boards

[`gerbers/`](gerbers) has the Gerber and Excellon drill files for a two-layer, 1.6 mm board. Zip
the folder and upload it to your PCB maker.

To regenerate them, and the PDF, after editing the design:

```sh
kicad-cli pcb export gerbers --board-plot-params -o gerbers/ wallbox-wifi-controller.kicad_pcb
kicad-cli pcb export drill --format excellon --excellon-separate-th -o gerbers/ wallbox-wifi-controller.kicad_pcb
kicad-cli sch export pdf -o schematic.pdf wallbox-wifi-controller.kicad_sch
```

## Files

| File | What it is |
|---|---|
| `wallbox-wifi-controller.kicad_pro` | The KiCad project: open this |
| `wallbox-wifi-controller.kicad_sch` | Schematic |
| `wallbox-wifi-controller.kicad_pcb` | PCB layout |
| `wallbox-wifi-controller.kicad_dru` | Custom design rules |
| `Drawings.pretty/`, `fp-lib-table` | Footprint library holding the wallbox drawing on the front of the board |
| `schematic.pdf` | PDF of the schematic |
| `gerbers/` | Gerber and drill files |
| `images/` | The renders and photo above |
| `video/` | The video above, and its preview picture |

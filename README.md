# ESP8266 Seeburg Wallbox

A 1960s Seeburg Wall-O-Matic 100 wallbox that plays music on Sonos. Press a key combination such as
**B7** and that track starts playing from Spotify on the Sonos speakers, the same as the wallbox
would once have told the diner's jukebox to play record B7.

| The wallbox | The interface board that goes inside it |
|---|---|
| ![The Seeburg Wall-O-Matic 100](images/seeburg-wallbox.jpg) | ![3D render of the interface board](pcb/images/pcb-3d.png) |

## History

I first did this project in [November 2013](https://phil.lavin.me.uk/2013/11/raspberry-pi-project-a-1960s-wallbox-interfaced-with-sonos),
with a Raspberry Pi outside the wallbox ([code](https://github.com/phil-lavin/raspberry-pi-seeburg-wallbox)).
The Pi, an opto-isolator circuit and the transformer sat on the other side of the wall. A C program
on the Pi decoded the wallbox's pulses and passed each selection to a PHP script that controlled Sonos.

The ESP8266 made it possible to do it 100% inside the wallbox. A small board, powered from the
wallbox's own 25 V AC supply, decodes the pulses and sends the selection over WiFi. Nothing is
outside the wallbox apart from the 25 V AC transformer that powers the wallbox itself.

## How it fits together

```
 Wallbox                Interface board                   Jukebox server              Sonos
 (25 V AC)              (inside the wallbox)              (on the home network)

 key pressed  -------->  opto-isolator -> ESP-07  ------->  PHP TCP server  -------->  plays the
 arm sweeps   pulses     decodes pulses   WiFi              looks up the      UPnP     Spotify track
 the contacts            shows it on      "play:B7"         Spotify track
                         the OLED
```

1. **The wallbox.** Pressing a key combination releases a rotating arm that sweeps a set of
   contacts. Each contact it passes completes the signal circuit across the 25 V AC supply, so a
   selection comes out as a train of AC pulses.
2. **The interface board** ([`pcb/`](pcb)) is powered from the same 25 V AC. An opto-isolator turns
   each pulse into a LOW on an ESP-07 (ESP8266) GPIO pin.
3. **The firmware** ([`firmware/`](firmware)) times the pulses, decodes the selection, shows it on a
   small OLED and sends `play:B7` over WiFi to the jukebox server, signed with a shared key so
   nothing else on the network can trigger plays. It updates over WiFi too, so the wallbox doesn't
   have to be opened again.
4. **The jukebox server** ([`server/`](server)) is a small PHP program on any always-on machine on the
   same network as the Sonos speakers. It looks the selection up in the track list and tells the
   Sonos speaker to play that track from Spotify. The same folder has the scripts that make the
   track list and print the title strips that go in the wallbox.
5. **The enclosure** ([`enclosure/`](enclosure)) is a 3D-printed box and lid for the board.

## The pulse train

For each selection the arm produces some pulses, a gap of about a third of a second, then some
more pulses. The first pulse of the train is a start signal, and the first pulse after the gap
just ends the gap, so neither is counted. Of the rest, X is the number before the gap (1 to 20) and
Y the number after it (0 to 4). X steps from 1 to 20 while Y stays at 0, then Y steps and X starts
again, so A1 is X = 1, Y = 0 and K0 is X = 20, Y = 4.

- The letter is A + 2Y, plus one more if X > 10, skipping I (the wallbox has no I).
- The number is X mod 10.

So A and B share Y = 0, C and D share Y = 1, and so on up to J and K. Measured on this wallbox,
pulses are about 75 ms closed and 59 ms open, and the gap is about 330 ms. On A, C, E, G and J
selections, the last pulse before the gap stays closed for about 1.45 s.

## Folders

| Folder | What's in it |
|---|---|
| [`firmware/`](firmware) | ESP8266 firmware (PlatformIO, Arduino framework) and a host-side test suite for the pulse decoder, including real selections captured from this wallbox |
| [`pcb/`](pcb) | KiCad 9 schematic and PCB for the interface board, Gerber and drill files, a PDF of the schematic and renders of the board |
| [`enclosure/`](enclosure) | STL files for the 3D-printed box and lid |
| [`server/`](server) | The PHP jukebox server that plays selections on Sonos, plus the track list, the scripts that build it, and the title strip generator |

Each folder has its own README with the details.

## Getting started

1. **Build the board.** Order it from the Gerbers in [`pcb/gerbers`](pcb/gerbers) and fit the parts
   in the [parts list](pcb#parts-list). Read [the earthing note](pcb#earthing) first.
2. **Set up the jukebox server** on a machine on the same network as the Sonos speakers, and make
   your track list. See [`server/`](server).
3. **Flash the firmware.** Fill in your WiFi and server details, and the same key as the server, in
   `firmware/secrets.ini`, flash it
   once over a USB serial adapter, then over WiFi after that. See [`firmware/`](firmware).
4. **Print the title strips** and put them in the wallbox.

## Related

- [raspberry-pi-seeburg-wallbox](https://github.com/phil-lavin/raspberry-pi-seeburg-wallbox): the
  original 2013 Raspberry Pi decoder, whose decoding maths this firmware keeps.
- [The 2013 blog post](https://phil.lavin.me.uk/2013/11/raspberry-pi-project-a-1960s-wallbox-interfaced-with-sonos):
  the wallbox, the power supply, the first interface circuit and the track cards.

## Licence

Released into the public domain under [the Unlicense](LICENSE). Do whatever you like with it.

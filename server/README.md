# Jukebox server

A small PHP program that receives selections from the wallbox and plays them on Sonos, plus the
track list and the tools that make it and the title strips for the wallbox.

Run it on any always-on machine on the same network as the Sonos speakers, such as a Raspberry Pi
or a home server. It finds the speakers itself, by multicast discovery.

## How it works

`src/app.php` listens on TCP port **8080**. Each connection goes:

```
server:  nonce:606b58b2a3a0b3870458982467b265c1
wallbox: play:B7 3f2a...(64 hex characters)
server:  OK: Playing track B7
```

Every command is signed with a key shared with the wallbox (see [Authentication](#authentication)).
The server replies `OK: Playing track B7` (or `ERROR: ...`) and closes the connection. It then looks
B7 up in `config/tracklist.json` to get a Spotify track ID, and plays that track on the Sonos
speaker named in `$speaker` at the top of `app.php` ("Living Room"). It uses the
[duncan3dc/sonos](https://github.com/duncan3dc/sonos) library.

Like a real jukebox, selections made while music is playing queue up after it. In detail
(`src/SonosGroup.php`):

- **If the speaker is playing its queue,** the track is added to the end of it.
- **Otherwise** (paused, stopped, or on another source such as TV, AirPlay or Spotify Connect), the
  queue is cleared, the speaker switches to the queue, and the track plays straight away.

Any other correctly signed command is logged and answered with `ERROR: Unknown command`. That
includes the firmware's `debug:` lines, which is how its diagnostics end up in the log.

## Authentication

So that nothing else on the network can make the wallbox play, every command is signed with
HMAC-SHA256 using a key shared between the server and the wallbox:

- When a connection opens, the server sends a random, single-use nonce: `nonce:<32 hex characters>`.
- The client replies with `<command> <signature>`, the signature being the hex
  HMAC-SHA256 of the nonce, a newline and the command.
- The server checks the signature against that connection's nonce. Anything unsigned, signed with
  the wrong key, or replayed from another connection is logged and answered with
  `ERROR: Bad signature`.

The key is a line of text in `config/hmac.key`. That file is git-ignored; `config/hmac.key.example`
shows the format. The key must match `jukebox_key` in the firmware's `secrets.ini`. To make one:

```sh
openssl rand -hex 32 > config/hmac.key
chmod 600 config/hmac.key
```

The server won't start without a key, or with the example's placeholder, `changeme`. The commands aren't encrypted, since a track number isn't
secret, just authenticated.

Plain `nc` can't send commands any more. To send one by hand, signed the same way the wallbox does:

```sh
php scripts/send.php play:B7 [host]
```

Everything is logged to stdout, so under systemd it goes to the journal.

## Requirements

- PHP 8.4 or later with the `soap`, `sockets`, `dom`, `mbstring`, `iconv` and `fileinfo` extensions
- [Composer](https://getcomposer.org)
- A Sonos speaker with Spotify linked to it in the Sonos app

The track card tools also need PHP's `imagick` extension, and `make_labels.sh` needs `pdflatex`
(with TikZ), `bc` and GNU `find`.

## Installing

```sh
composer install
php src/app.php
```

First, edit `$speaker` in `src/app.php` to the name of your Sonos room, and create the key as
described in [Authentication](#authentication).

To run it as a service, edit the user and paths in `systemd/jukebox-api.service`, then:

```sh
sudo cp systemd/jukebox-api.service /etc/systemd/system/
sudo systemctl enable --now jukebox-api
journalctl -u jukebox-api -f
```

## Tests

```sh
php tests/run.php
```

The tests cover the signing (including a known answer from OpenSSL, and unsigned, tampered,
wrong-key and replayed commands), the track list (including that `config/tracklist.json` has
exactly A1 to K0), and the queueing rules in `SonosGroup.php` against a fake speaker. They also
start a copy of the server on a random port, with a test key and a speaker that doesn't exist, and
talk to it over TCP. Nothing plays, so they're safe to run on the live machine. They need the same
PHP and `composer install` as the server.

## The track list

`config/tracklist.json` maps each of the 100 selections, A1 to K0, to a Spotify track:

```json
"J1": {
    "spotifyId": "0jWgAnTrNZmOGmqgvHhZEm",
    "title": "What's Up?",
    "artist": "4 Non Blondes"
}
```

The server reads it at start-up, so restart it after changing the list.

### Making a new track list from a Spotify playlist

Start with a Spotify playlist of 100 tracks.

1. **Save the playlist data.** Open `https://open.spotify.com/embed/playlist/<playlist id>` in a
   browser and view the page source. Copy the contents of the
   `<script id="__NEXT_DATA__" type="application/json">` tag into `config/playlist.json`. That file
   holds a Spotify session token, so it's git-ignored. Don't share it.
2. **Convert it to a sorted list.** This writes the tracks sorted by artist, then title:

   ```sh
   php src/convert-playlist.php > config/tracklist-orig.json
   ```
3. **Number the tracks.** This assigns A1, A2, ... K0 in that order, and writes the track list:

   ```sh
   php src/add-track-numbers.php > config/tracklist.json
   ```

If you're making title strips too, step 3 of the next section replaces this numbering with the
order of the strips.

## Title strips

Each title strip in the wallbox holds two selections, e.g. A1 and A2. Two templates in `in/`,
orange and green, alternate from strip to strip.

1. **Get Arial Bold.** It isn't included because it can't be redistributed. Copy it to
   `fonts/ARIALBD.TTF`. On a Mac it's `/System/Library/Fonts/Supplemental/Arial Bold.ttf`.
2. **Make the strip images.** `cards.php` sorts the tracks in `config/tracklist.json` by artist,
   then title, and writes one image per strip to `out/` (`A1.png` holds A1 and A2, `A3.png` holds
   A3 and A4, and so on). It fills the strips in the letter order set by `$letter_order`: J, K, G,
   H, then A to F. Change it to suit the order of the strips in your wallbox.
3. **Save the new numbering.** `cards.php` also prints the track list with the numbers that match
   the strips. It reads `config/tracklist.json`, so write to a temporary file first:

   ```sh
   php src/cards.php > /tmp/tracklist.json && mv /tmp/tracklist.json config/tracklist.json
   ```
4. **Lay them out for printing.** This puts the strips, 77 x 25 mm each, on A4 pages in two columns
   with cut lines, and writes `labels/labels.pdf`:

   ```sh
   scripts/make_labels.sh
   ```

`out/` and `labels/labels.pdf` hold the strips for the current track list.

## Files

| File | What it is |
|---|---|
| `src/app.php` | The TCP server |
| `src/CommandAuth.php` | Signs and checks commands (HMAC-SHA256 with a per-connection nonce) |
| `src/SonosGroup.php` | Plays a Spotify track on the Sonos speaker, queueing it if music is playing |
| `src/TrackList.php` | Looks a selection up in the track list |
| `src/convert-playlist.php` | Turns saved Spotify playlist data into a sorted track list |
| `src/add-track-numbers.php` | Numbers a sorted track list A1 to K0 |
| `src/cards.php` | Makes the title strip images and the matching track list |
| `scripts/make_labels.sh` | Lays the title strips out as a printable PDF |
| `scripts/send.php` | Sends a signed command to the server by hand |
| `tests/run.php` | The tests |
| `config/tracklist.json` | The track list the server uses |
| `config/tracklist-orig.json` | The sorted track list from the playlist, before numbering |
| `config/hmac.key` | The shared key (not committed; see [Authentication](#authentication)) |
| `config/hmac.key.example` | The format of `config/hmac.key`, with a placeholder that the server rejects |
| `in/` | The title strip templates |
| `out/` | The title strip images for the current track list |
| `labels/labels.pdf` | The title strips, ready to print |
| `systemd/jukebox-api.service` | systemd unit to run the server as a service |
| `composer.json`, `composer.lock` | PHP dependencies |

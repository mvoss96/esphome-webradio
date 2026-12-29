# ESPHome web radio

Firmware for a small internet radio built on ESPHome: an ESP32-S3 with a MAX98357A amplifier,
an ST7735 160×128 display and a rotary encoder with push button.

- Internet radio from a station list stored on the device (MP3, Opus and FLAC streams).
- Sendspin playback, for example from Music Assistant.
- The sound of a PC over [UDP Audio Stream](https://github.com/mvoss96/udp-audio-stream), 0.11 to 0.15 seconds behind the picture.
- Display UI built with LVGL: clock, now playing, station carousel with logos, settings, info.
- Web page on the device for playback control and for adding, renaming and sorting stations.
- Works without Home Assistant. Home Assistant is optional and only adds entities and actions.

## Hardware

| Part | Pins |
|------|------|
| ESP32-S3, 8 MB flash, 2 MB PSRAM | |
| MAX98357A (I²S) | LRCLK GPIO5, BCLK GPIO4, DIN GPIO6 |
| ST7735 160×128 (SPI) | CLK GPIO16, MOSI GPIO15, CS GPIO17, DC GPIO18, RST GPIO8, backlight GPIO7 (PWM, inverted) |
| Rotary encoder | A GPIO38, B GPIO47, button GPIO21 |

The display is used in landscape (LVGL rotation 270°). The ST7735 controller has 132×162 pixels of
memory; `offset_*` and `pad_*` in `displays/st7735-160x128.yaml` describe that window. With wrong pads a strip of
noise shows at one edge.

### Other displays

The layout of `ui/lvgl.yaml` is drawn for 160×128 and scaled to the display size in the display package's substitutions
`screen_width` and `screen_height`: positions and widths by `sx` (width / 160), heights by `sy`
(height / 128), fonts, radii and square parts such as the carousel tiles by the smaller of the two.
`corner_inset` moves the top and bottom rows away from the sides on panels with rounded corners.
Displays with about the same aspect ratio as 160×128 (1.25) look like the original; a square or
portrait display would need its own layout.

A package in [`displays/`](displays) holds the display, its backlight and these substitutions:

| File | Display |
|------|---------|
| [`displays/st7735-160x128.yaml`](displays/st7735-160x128.yaml) | ST7735 1.8" 160×128 |
| [`displays/jd9853-296x240.yaml`](displays/jd9853-296x240.yaml) | JD9853 2.01" IPS 240×296 in landscape, wired like the ST7735; only for `ui/lvgl.yaml` |
| [`displays/jc8048w550.yaml`](displays/jc8048w550.yaml) | 5" 800×480 touch display of the Guition JC8048W550; only for `ui/touch.yaml`, see [Touch UI](#touch-ui) |

List one of them after the UI, which reads these substitutions:

```yaml
packages:
  webradio:
    url: https://github.com/mvoss96/esphome-webradio
    files:
      - core.yaml
      - ui/lvgl.yaml
      - displays/jd9853-296x240.yaml
      - {path: inputs/encoder.yaml, vars: {a_pin: GPIO38, b_pin: GPIO47, button_pin: GPIO21}}
```

Station logos are stored at the size the display shows them (74 px on 160×128, 137 px on
296×240). After a display change they are loaded again.

## Packages

The firmware is split into packages:

| File | Content |
|------|---------|
| `core.yaml` | Audio pipeline and equalizer, station list, Sendspin, AirPlay, UDP Audio Stream, media player, web page, Home Assistant actions, time, Wi-Fi and OTA. No display or input code. |
| `displays/` | A display with its backlight, for `ui/lvgl.yaml`, `ui/color.yaml` and `ui/touch.yaml`, see [Other displays](#other-displays). |
| `ui/lvgl.yaml` | "Karussell", the colour LVGL UI: fonts, pages, carousel, station logos. |
| `ui/color.yaml` | "Senderfarben", the colour field UI: every station fills the screen with the colour of its logo (station logos, screens from the `color_ui` component). Example: `example/color-radio.yaml`. |
| `ui/retro.yaml` | Amber dot-matrix UI for the LilyGO T-Display-S3 (display, backlight, screens from the `retro_ui` component); also uses `ui_next` / `ui_prev` for station keys. Example: `example/retro-radio.yaml`. |
| `ui/round.yaml` | Round colour LVGL UI for a GC9A01 1.28" 240×240 display (display, backlight, station logos, screens from the `round_ui` component). Example: `example/round-radio.yaml`. |
| `ui/touch.yaml` | "Touch", the UI for an 800×480 touch display (station logos, screens from the `touch_ui` component). Example: `example/touch-radio.yaml`. |
| `inputs/encoder.yaml` | Rotary encoder with push button; by default turn `ui_up` / `ui_down`, click `ui_enter`, hold `ui_back`. |
| `inputs/button.yaml` | One push button that runs one action, optionally a second one on a long press (`hold`, 600 ms); include it once per button. |

### Several UIs

List two UI packages to switch between them while the radio runs:

```yaml
      - ui/lvgl.yaml
      - ui/color.yaml
      - displays/st7735-160x128.yaml
```

The Home Assistant select "Design", the list behind the entry "Design" on the device and the settings of the web page
change the UI; with only one UI none of them appears. The choice survives a restart; the first UI in the list is shown
until one is picked. `ui/lvgl.yaml` and `ui/color.yaml` can be combined on the 160×128 display; `ui/round.yaml` and
`ui/retro.yaml` bring their own display.

A UI only displays the state of the core. Its package adds an entry to `ui_host`:

```yaml
ui_host:
  uis:
    - name: Mein Display
      on_show:            # comes on screen: display the current state
        - lambda: ...
      on_hide:            # another UI comes on screen: stop timers
        - lambda: ...
      on_volume_changed:
        - lambda: ...
```

The host passes events and input only to the UI on screen. An entry lists only the events it needs; without any UI
package the radio runs without a display. All events are described at the top of `core.yaml`.

### Inputs

Inputs only call actions, so any button, the encoder or a Home Assistant automation can drive the radio:

| Action | Effect |
|--------|--------|
| `ui_up`, `ui_down` | Next / previous entry; volume on the playing screen |
| `ui_enter`, `ui_back` | Confirm / one level back |
| `ui_next`, `ui_prev` | Keys up / down of `ui/retro.yaml`: station on the playing screen, otherwise like `ui_up` / `ui_down` |
| `volume_up`, `volume_down` | Volume ±5 % |
| `station_next`, `station_prev` | Next / previous station |
| `mute_toggle` | Mute / unmute |
| `power_toggle` | Stop, or play the last station |

Each input is one entry with its pins and actions. Here the encoder only sets the volume and mutes,
and four buttons navigate the UI:

```yaml
packages:
  webradio:
    url: https://github.com/mvoss96/esphome-webradio
    files:
      - core.yaml
      - ui/lvgl.yaml
      - displays/st7735-160x128.yaml
      - path: inputs/encoder.yaml
        vars: {a_pin: GPIO38, b_pin: GPIO47, button_pin: GPIO21, role: volume}
      - {path: inputs/button.yaml, vars: {pin: GPIO1, action: ui_up}}
      - {path: inputs/button.yaml, vars: {pin: GPIO2, action: ui_down}}
      - {path: inputs/button.yaml, vars: {pin: GPIO3, action: ui_enter}}
      - {path: inputs/button.yaml, vars: {pin: GPIO4, action: ui_back}}
```

`role` sets the encoder's actions:

| `role` | Turn | Click | Hold |
|--------|------|-------|------|
| `navigate` (default) | `ui_up` / `ui_down` | `ui_enter` | `ui_back` |
| `volume` | `volume_up` / `volume_down` | `mute_toggle` | `power_toggle` |

`up`, `down`, `click` and `hold` in `vars` override single actions.

## Use

Add the packages to a device file, as in [`example/web-radio.yaml`](example/web-radio.yaml):

```yaml
esphome:
  name: web-radio
  friendly_name: Web Radio

packages:
  webradio:
    url: https://github.com/mvoss96/esphome-webradio
    files:
      - core.yaml
      - ui/lvgl.yaml
      - displays/st7735-160x128.yaml
      - {path: inputs/encoder.yaml, vars: {a_pin: GPIO38, b_pin: GPIO47, button_pin: GPIO21}}
```

The packages expect the device file (or another package) to provide `logger`, `api`, `ota`,
`wifi` and two sensors with these ids, which the info page shows:

- `wifi_signal_strength` (`wifi_signal` sensor)
- `ip_address` (`wifi_info` text sensor)

Tested with ESPHome 2026.11.1.

Per-device settings go under `substitutions:` in the device file:

| Substitution | Default | Purpose |
|--------------|---------|---------|
| `highpass_frequency` | `90Hz` | Lowest frequency sent to the speaker; 90 Hz fits a Visaton FRS 8 M in a closed 1 l box. |
| `i2s_lrclk_pin`, `i2s_bclk_pin`, `i2s_dout_pin` | `GPIO05`, `GPIO04`, `GPIO06` | I²S pins of the amplifier. |

## Operation

| Screen | Turn | Click | Hold |
|--------|------|-------|------|
| Clock | Volume | Main menu | – |
| Now playing | Volume | Main menu | Stop, then main menu |
| Main menu | Move | Settings / back to what plays / play the station | Back to the clock or playing screen |
| Settings | Move | Back / equalizer / edit the dim time / info | Back |
| Equalizer | Select band / change it | Edit on/off | Leave editing, then back |

The main menu is one row: "Einstellungen" on the left, then the playing source (Sendspin) if
any, then all stations. It opens on the playing station or source, otherwise on the last
station. The playing tile has an accent border.

Settings, equalizer and info are lists below a header with the title and the time. A white bar
marks the selection; it turns amber while a value is edited (the dim time, an equalizer band).
The equalizer page (Einstellungen → Equalizer) shows bass, mid and treble as sliders.

While the display is dimmed, the first input only wakes it. The dim time is a setting in the
settings menu (and the Home Assistant entity "Display abdunkeln nach"); 0 turns dimming off.

### Colour field UI

`ui/color.yaml` uses the same hardware as `ui/lvgl.yaml`, see [Several UIs](#several-uis) for having both.

| Screen | Shows | Turn | Click | Hold |
|--------|-------|------|-------|------|
| Clock | Time and date | Volume | Station list | – |
| Now playing | Station: its name on its colour. Track: cover, title, artist and remaining time on a colour of the cover; the lower part fills with the position | Volume | Station list | Stop, then station list |
| Station list | One band per station in its colour; "Einstellungen" comes before the first station | Move | Play the station / settings | Back to the clock or playing screen |
| Settings, Klang | Bands: sound, dim time, info; bass, mid and treble | Move | Open | Back |
| Value | Volume, dim time or an equalizer band; the screen fills with the value | Change | Back (volume: station list) | Back (volume on the playing screen: stop) |

The colour of a station is the strongest colour of its logo; a logo with only greys gives dark grey. While there is no
logo, the name selects one of eight colours. Menus close after 20 s without input. The layout is fixed to 160×128;
of the packages in `displays/` only the ST7735 fits it.

### Round UI

`ui/round.yaml` uses the same pins as the ST7735; the backlight output on GPIO7 is not inverted.

| Screen | Shows | Turn | Click | Hold |
|--------|-------|------|-------|------|
| Clock | Analog clock with date | Volume | Station list | – |
| Now playing | Station: logo, name and volume ring. Track: cover, title, artist, progress bar and times; the volume ring appears after a change | Volume | Station list | Stop, then station list |
| Station list | Five stations with logo and name, the selected one in the middle; a mark at the right edge shows the position in the list. With several UIs the entry "Design" comes before the first station | Move | Play the station or list the UIs | Back to the clock or playing screen |

It has no other settings: equalizer and dim time are set on the web page or in Home Assistant.

### Touch UI

`ui/touch.yaml` runs on a Guition JC8048W550: ESP32-S3 (16 MB flash, 8 MB PSRAM), 5" 800×480 display with capacitive
touch and a speaker amplifier on one board. `displays/jc8048w550.yaml` holds all its pins, so
[`example/touch-radio.yaml`](example/touch-radio.yaml) needs no input packages.

| Screen | Shows | Touch |
|--------|-------|-------|
| Clock | Time and date | Anywhere: controls |
| Now playing | Station: its name on the colour of its logo. Track: cover, title and artist | Anywhere: controls |
| Controls | Volume, "Sender", "Stopp" (station), "Pause" / "Weiter" (track) or "Start" (last station), "Einstellungen"; clock, station or track above them | Drag the volume; above the controls: close them |
| Stations | Nine tiles in the colours of the stations | Play; drag to scroll with more than nine |
| Settings | Bass, mid, treble and dim time | Drag a value; info; list of UIs |

The first touch only opens the controls and brightens the display. They close after 6 s without a touch, the other
screens after 20 s. A slider moves by the distance of the finger, wherever in its row the drag starts, so a tap never
changes a value.

## Web page

`http://<radio>/` shows what the display shows: the playing station or source (AirPlay, Sendspin, UDP Audio) with
title, artist, cover and the playing bars, a button (stop for a station and UDP Audio, pause/resume for AirPlay and Sendspin), the volume
and a tile per station.
"Einstellungen" (`/#einstellungen`) sets bass, mid, treble and the dim time.
"Sender verwalten" (`/#sender`) edits the list: search radio-browser.info, add, rename, drag to sort,
remove, then "Aufs Radio übertragen". Search and logos are loaded by the browser, not by the radio.

API used by the page:

| Request | Body / response |
|---------|-----------------|
| `GET /api/status` | JSON: `station`, `source` (`""`, `radio`, `airplay`, `sendspin`, `udp`), `paused`, `live` (a station or a stream without an end), `title`, `artist`, `volume`, `muted`, `ha`, `bass`, `mid`, `treble`, `dim`, `design` (index of the UI on screen, -1 without one), `designs` (names of the UIs), `cover` (id of the cover, 0 for none), `page` (id of the served page; an open page reloads when it changes) |
| `GET /api/cover` | the cover the display shows, as BMP |
| `GET /api/stations` | one `name<TAB>stream-url<TAB>logo-url` line per station |
| `POST /api/stations` | same text format; replaces the list |
| `POST /api/play` | station index |
| `POST /api/volume` | 0–100 |
| `POST /api/stop` | – |
| `POST /api/pause` | – (AirPlay and Sendspin) |
| `POST /api/resume` | – |
| `POST /api/setting` | `key=value` lines; keys `bass`, `mid`, `treble` (dB), `dim` (seconds), `design` (index of the UI) |

To work on the page without flashing, serve it from the repo and let it talk to a running radio:

```bash
python tools/web_dev_server.py <radio address>
```

Then open `http://localhost:8765/`. Changes to `components/radio_web/index.html` only need a reload;
only changes to the API need a new firmware.

## Home Assistant

Optional. The radio does not reboot without an API connection; the info page and the web page show
whether Home Assistant is connected.

The media player entity carries the state, volume and mute only. What plays is in three text sensors,
empty while nothing plays: "Quelle" (Radio, AirPlay, Sendspin or UDP Audio), "Titel" and "Künstler" (of an AirPlay or
Sendspin track). "Sender" is the station picked last, also while something else or nothing plays.

Actions:

- `esphome.<name>_set_stations` with `names`, `urls`, `logos` (lists of equal length)
- `esphome.<name>_play_station` with `nummer` (1-based)

## Components

| Component | Purpose |
|-----------|---------|
| `equalizer` | Speaker platform with biquad filters between the media player and the I²S speaker. |
| `station_logos` | Looks up station logos (radio-browser.info), resizes them via wsrv.nl, stores them in the `logos` flash partition and scales only the logos on screen into display buffers. |
| `ui_host` | Shows one of the UIs, passes the core's events and the input on to it and adds the select "Design". |
| `radio_ui` | C++ helpers for the LVGL pages: main menu carousel, playing background, page transition. |
| `color_ui` | Screens and navigation of `ui/color.yaml`. |
| `round_ui` | Screens and navigation of `ui/round.yaml`. |
| `touch_ui` | Screens and touch handling of `ui/touch.yaml`. |
| `ui_draw` | Drawing helpers shared by `color_ui` and `touch_ui`: colours, text and a canvas that redraws only what changed. |
| `radio_web` | The web page and its API on ESPHome's web server. |

## Memory

The module has only 2 MB PSRAM. `psram: ignore_not_found` must stay at its default; with `false`
ESPHome enables network buffers sized for 8 MB modules and allocations start failing while streaming.
For the same reason `core.yaml` limits the Sendspin buffer to 300 kB, a Sendspin cover to its uncompressed
size and the AirPlay cover kept for the Home app to 64 KB.

The flash holds two 3 MB app partitions for OTA, the settings (NVS) and a 1.5 MB `logos` partition
for station logos (one 12 KB record per logo, 128 records). Without that partition the logos
are kept in PSRAM and downloaded again after every restart. Changing the partition table needs one flash over USB; it moves the NVS
partition, so the station list and settings are reset. Save the list beforehand with
`GET /api/stations` and restore it with `POST /api/stations`.

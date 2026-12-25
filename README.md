# Subdio

A quiet weather app for Windows. It shows live readings from ground stations across India, over a sky that moves with the real rain and wind.

**[subdio.gt.tc](https://subdio.gt.tc/)** has the downloads, live weather to try, and a puzzle.

The name comes from the Latin *sub dio*: under the open sky.

![Subdio in six themes](docs/screens.png)

## What it does

- Shows temperature, humidity, wind and rain from the [Weather Union](https://www.weatherunion.com/) station that covers your place.
- Finds your place by name. Type a city, an area or a landmark; suggestions appear as you type, forgive small typos and know old names such as Calcutta or Bangalore.
- Keeps your last 24 hours as a strip of bars. Move along it to look back at any half hour.
- Sends a Windows notification for rain, heavy rain, heat, cold and high wind. You choose the levels.
- Has six themes. The top button switches between your light and dark ones, or steps through all six.
- Waits in the tray. Closing the window suspends it, so it opens again at once. It can also get ready when you sign in to Windows.
- Can show more when you want it. **Settings > Extras** has two switches:
  - **Weather details:** feels like, dew point, high and low, sunrise and sunset, moon, wind, air quality and clouds. These use no Weather Union calls. The stations don't measure clouds, so those are estimates from [Open-Meteo](https://open-meteo.com/).
  - **Map:** a street map in the colours of your theme. Click anywhere to check the weather there.

It is an independent app and is not made or endorsed by Weather Union or Zomato.

## Install

Download a setup file and run it. It installs for your user only and needs no administrator rights.

| Setup file | For |
| --- | --- |
| [`Subdio_setup.exe`](https://github.com/Prithwish21/subdio/releases/latest/download/Subdio_setup.exe) | Windows 10 and 11 |
| [`Subdio_Lite_setup.exe`](https://github.com/Prithwish21/subdio-lite/releases/latest/download/Subdio_Lite_setup.exe) | Old and slow PCs, see below |

The setup files aren't code-signed, so Windows SmartScreen may warn you. Choose **More info**, then **Run anyway**, if you trust this source.

## Subdio Lite, for old and slow PCs

A separate program with the same look, written in plain C. It has [its own repository](https://github.com/Prithwish21/subdio-lite). It is one 200 KB file that needs nothing else on the PC, and the two can be installed side by side.

| | Subdio | Subdio Lite |
| --- | --- | --- |
| Memory with the window open | about 134 MB | about 1.3 MB |
| Memory in the tray | about 75 MB | about 0.4 MB |
| Setup file | 1.6 MB | 0.16 MB |
| Processor | 64-bit | any since the Pentium |
| Windows | 10 and 11 | made for 2000, XP, Vista, 7, 8, 10 and 11 |

Memory is what the program needs for itself, measured on Windows 11. That is also the only version Lite has run on so far.

Lite has the live readings, the place search, the last 24 hours, the weather details, the alerts and all six themes. It leaves out the moving sky and the map. With alerts on it waits in the tray and checks twice an hour. With alerts off, closing the window ends it. If the full Subdio is on the same PC, Lite offers to use its name, key and place.

It brings its own encryption, [BearSSL](https://bearssl.org/), because old versions of Windows can't open today's secure connections. Its data is in `%APPDATA%\app.subdio.lite`.

## First start

Subdio asks for three things: your name (optional), a Weather Union API key, and your place.

To get a key:

1. Open the [Weather Union dashboard](https://www.weatherunion.com/dashboard/) and choose **Sign In**.
2. Click **Onboard** and finish signing up.
3. Copy your API key and paste it into Subdio.

You can change all of this later in Settings, which opens from the place name at the top.

Full weather stations are in and around Delhi, Mumbai, Kolkata, Bengaluru, Hyderabad, Chennai and Pune. In the other cities Weather Union only measures rain. The search marks those places **Rain only**, and Subdio shows today's rain there in place of a temperature.

For a city or a landmark, Subdio asks up to four nearby stations until one reports a temperature. You can also enter coordinates or a Weather Union locality ID.

## Keyboard

| Keys | Action |
| --- | --- |
| `Ctrl` `,` | Open or close Settings |
| `F5` or `Ctrl` `R` | Refresh |
| `←` `→` on the day strip | Look back and forward |
| `↑` `↓` `Enter` in the search | Choose a suggestion |
| `Esc` | Close the suggestions or Settings, or return to now |

## How it saves API calls

- A saved reading is shown at once, and nothing is fetched while it is under 15 minutes old.
- It checks every 15 minutes, every 5 while it rains or an alert is active, and every 30 at night or in the tray.
- Manual refresh works once every 2 minutes. Overlapping requests share one call.
- After sleep it makes one request at most.
- Failures wait 2, 5, 15, then 30 minutes. A used-up quota pauses requests until midnight IST.

## Your data

Everything stays on your PC, in `%APPDATA%\app.subdio.desktop`: settings in `config.json`, readings in `cache.json`. The API key is stored there as plain text. Subdio talks to Weather Union, and to three other services only when you use them:

- **Place search:** the station list is built in and works offline. When it has fewer than three matches, the words you typed are looked up with [Photon](https://photon.komoot.io/), a free search over OpenStreetMap. Your key and your saved place are not sent.
- **Map:** if you turn it on, OpenStreetMap can see the area you look at.
- **Weather details:** if you turn them on, Open-Meteo gets your place's position, rounded to about a kilometre, at most twice an hour while the window is open.

## Build it yourself

You need [Node.js](https://nodejs.org/), [Rust](https://rustup.rs/) and a C compiler. Visual Studio works, and so does the much smaller MinGW:

```powershell
winget install Rustlang.Rustup
winget install BrechtSanders.WinLibs.POSIX.MSVCRT
rustup toolchain install stable-x86_64-pc-windows-gnu
rustup default stable-x86_64-pc-windows-gnu
```

Open a new terminal in this folder, then:

```powershell
npm install
npx tauri dev
npx tauri build
```

`npx tauri dev` runs the app while you work on it. `npx tauri build` makes the optimized version in `src-tauri\target\release`. If you prefer `cargo tauri dev` and `cargo tauri build`, run `cargo install tauri-cli --locked` once first.

Run the tests with `npm test`, and with `cargo test` in `src-tauri`.

Subdio Lite only needs MinGW. In the `lite` folder, `mingw32-make -j` builds it and `mingw32-make test` runs its checks.

`mingw32-make` in the `setup` folder makes both setup files, in `setup\build`. It needs both programs and [NSIS](https://nsis.sourceforge.io/). If NSIS isn't on your PATH, add `"NSIS=C:\Program Files (x86)\NSIS\makensis.exe"`. `mingw32-make lite` makes only the one of Subdio Lite.

## The website

`website` holds the pages about Subdio, and a hard puzzle whose first winner gets a weather key. `npm run website` makes the folder to upload. [Its own guide](website/README.md) has the details.

## Credits

Weather readings: [Weather Union](https://www.weatherunion.com/). Cloud cover: [Open-Meteo](https://open-meteo.com/), under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Map data and place search: © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright), searched with [Photon](https://github.com/komoot/photon). The station list comes from [weather-union-rs](https://github.com/croyla/weather-union-rs) by Aayush Rai, used under the MIT License, whose text is in [docs/weather-union-rs-license.txt](docs/weather-union-rs-license.txt). Subdio Lite contains BearSSL by Thomas Pornin, also under the [MIT License](lite/bearssl/LICENSE.txt). Names were tidied, and most station types were checked again in December 2026.

## Layout

| File | Contents |
| --- | --- |
| `src-tauri/src/main.rs` | Window, tray, notifications and the commands the page can call |
| `src-tauri/src/engine.rs` | When to call the API, and the state the window shows |
| `src-tauri/src/weather.rs` | API client, conditions, alert rules and demo data |
| `src-tauri/src/cache.rs` | Settings, saved readings, history and the call counter |
| `src-tauri/src/geocoder.rs` | Online search for places that are not in the station list |
| `src-tauri/src/curtain.rs` | Fades the window in and out |
| `src-tauri/src/startup.rs` | The "keep ready after sign-in" setting |
| `src/app.ts` | The interface |
| `src/finder.ts` | The search box and its suggestions |
| `src/places.ts`, `src/stations.txt` | Place names, how they are matched, and the station list |
| `src/particles.ts` | The sky |
| `src/details.ts` | Feels like, dew point, sun and moon |
| `src/map.ts` | The map |
| `src/icons.ts` | Icons, including the moon in its current phase |
| `lite/` | Subdio Lite: window in `app.c`, pages in `pages.c`, drawing in `paint.c`, connections in `net.c`, everything that can be tested in `logic.c` |
| `setup/` | The setup files: steps in `setup.nsi`, their window in `window.c`, and `icon.mjs`, which draws every icon |
| `website/` | The website, with its text in `pages/` and the puzzle in `puzzle/` |

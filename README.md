# Pebble apps

Apps and watchfaces for the Pebble Time 2 (build platform `emery`).

## Layout

- `apps/<name>/`: one folder per app, each a complete Pebble project that builds on its own.
- `shared/`: create it only when two apps need the same code.

| App | What it does |
| --- | --- |
| [starter-face](apps/starter-face) | Minimal watchface with time and date |
| [button-test](apps/button-test) | Counter app for testing buttons, vibration, and installs |
| [uplift-monitor](apps/uplift-monitor) | Progress of the GTA3 campaign toward Code Health 10 |

## Set up the SDK (once)

The SDK does not run natively on Windows, so use Ubuntu 24.04 or newer in WSL.
If WSL is missing, run `wsl --install -d Ubuntu-24.04` in PowerShell first.
Then, in Ubuntu:

```sh
sudo apt update
sudo apt install build-essential curl nodejs npm libsdl2-2.0-0 libglib2.0-0 libpixman-1-0 zlib1g libsndio7.0
curl -LsSf https://astral.sh/uv/install.sh | sh
```

Open a new terminal, then:

```sh
uv tool install pebble-tool --python 3.12
pebble sdk install latest
```

## Build and run

`F:\Code\pebapps` is `/mnt/f/Code/pebapps` in WSL.

```sh
cd /mnt/f/Code/pebapps/apps/starter-face
pebble build
pebble install --emulator emery
```

To install on the watch, open Devices in the Pebble phone app, tap the three dots
on the watch, and turn on Dev Connection. Then:

```sh
pebble login                  # once
pebble install --cloudpebble
```

## Add an app

```sh
cd /mnt/f/Code/pebapps/apps
pebble new-project --c my-app
```

In the new `package.json`, set `targetPlatforms` to `["emery"]`, and set `watchface`
to `true` for a watchface or `false` for an app. When copying an existing app
instead, give the copy a new `name`, `displayName`, and `uuid` (run `uuidgen`),
because the watch treats two apps with the same UUID as one.

Docs: <https://developer.repebble.com>

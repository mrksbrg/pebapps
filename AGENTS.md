# Pebble apps monorepo

- Each folder in `apps/` is a standalone Pebble project. Run `pebble` commands from inside it, in WSL or Linux, not in Windows.
- Target `emery` (Pebble Time 2, 200x228, color) unless an app's `package.json` says otherwise. Lay out from the window bounds.
- Create `shared/` only when two apps need the same code.
- Every app needs its own `uuid` in `package.json`. Add new apps to the table in `README.md`.
- After a change, run `pebble build`, `pebble install --emulator emery`, and `pebble screenshot --no-open shot.png`, and look at the result. Add `--vnc` to the emulator commands when there is no display.
- Docs index: https://developer.repebble.com/llms.txt

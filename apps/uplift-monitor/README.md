# GTA3 Uplift

Shows how far the game code in the CodeScene project `_GTA3-uplift` has come toward Code
Health 10. Up and Down change the screen, Select fetches the numbers again.

1. **GTA3 Uplift**: the share of the lines that are in files at 10, the number of those
   files, and the average weighted by lines
2. **Smells**: how many code smells are left, their trend since the start, and the three
   most common types. Every file below 10 has at least one, and a file at 10 has none.
3. **Machines**: the last refactoring step each machine has pushed to GitHub, with the
   file's score before and after. For the desktop, which tests for the others, the last
   commit. Green means less than 2 hours old.
4. **Trend**: the average in every analysis since the campaign began
5. **Files**: how many files are at 10, 9 to 10, 4 to 9 and below 4, at the start and now
6. **Lowest**: the five files with the lowest score

Files are counted as on the campaign's dashboard: those already at 10 before the campaign,
the test harness and the files that no machine can compile are left out. CodeScene analyzes
`master`, so work that is not merged yet is missing, and the numbers change only after a
new analysis.

The phone asks CodeScene's API and GitHub directly, so no PC is needed. The first time, it fetches
every analysis since the start, about 10 MB. It keeps the results and later fetches only
new analyses.

## Buzzing

The watch opens the app every 30 minutes from 9:00 to 21:30, checks for news, and closes it
again. It buzzes only when a person has to do something, not for progress. It never buzzes from 22:00 to 9:00: news from the night waits until 9:00.

- A new pull request in `mrksbrg/gta3-decomp` can be merged: a short buzz, once for each.
  The first screen and the Machines screen show it until it is merged. A pull request with
  conflicts does not count.
- A machine is blocked and needs a person: a long, strong buzz, once for each block. The
  machine turns red on the Machines screen.

The app learns about blocked machines from `status.json` on the branch `campaign/status` of
`mrksbrg/gta3-decomp`. Whoever runs the campaign has to keep it up to date:

```json
{ "blocked": [{ "lane": "mac", "since": 1798376000, "what": "Disk is full, free some space" }] }
```

- `lane`: `lap1`, `lap2`, `mac` or `win`
- `since`: when the block began, in Unix seconds. Keep it while the same block lasts: a
  later time makes the watch buzz again.
- `what`: what the person has to do, in at most 37 characters. The file is public.

When nothing is blocked, the list is empty.

## Set up

1. Create an access token at <https://codescene.io/users/me/pat>, with the account that
   has the project.
2. In the Pebble phone app, open the settings of GTA3 Uplift, paste the token, and save.

The token is kept on the phone. Never put it in this repo.

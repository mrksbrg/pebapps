# GTA3 Uplift

Shows how far the game code in the CodeScene project `_GTA3-uplift` has come toward Code
Health 10. Up and Down change the screen, Select fetches the numbers again.

1. **GTA3 Uplift**: the share of the lines that are in files at 10, the number of those
   files, and the average weighted by lines
2. **Trend**: the average in every analysis since the campaign began
3. **Files**: how many files are at 10, 9 to 10, 4 to 9 and below 4, at the start and now
4. **Lowest**: the five files with the lowest score

Files are counted as on the campaign's dashboard: those already at 10 before the campaign,
the test harness and the files that no machine can compile are left out. CodeScene analyzes
`master`, so work that is not merged yet is missing, and the numbers change only after a
new analysis.

The phone asks CodeScene's API directly, so no PC is needed. The first time, it fetches
every analysis since the start, about 10 MB. It keeps the results and later fetches only
new analyses.

## Set up

1. Create an access token at <https://codescene.io/users/me/pat>, with the account that
   has the project.
2. In the Pebble phone app, open the settings of GTA3 Uplift, paste the token, and save.

The token is kept on the phone. Never put it in this repo.

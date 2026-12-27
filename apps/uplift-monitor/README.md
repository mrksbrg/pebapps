# GTA3 Uplift

Shows how much of the game code (`src/`) in the CodeScene project `_GTA3-uplift` has
reached Code Health 10:

- the ring: the share of the lines that are in files at 10
- the number of files at 10, of all files with a score
- the average Code Health, weighted by lines

Select fetches the numbers again. They change only when CodeScene has analyzed the project
again. The phone asks CodeScene's API directly, so no PC is needed.

## Set up

1. Create an access token at <https://codescene.io/users/me/pat>, with the account that
   has the project.
2. In the Pebble phone app, open the settings of GTA3 Uplift, paste the token, and save.

The token is kept on the phone. Never put it in this repo.

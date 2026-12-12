# AwayWatch: notes for Claude

HomeWatch's standalone second version for the LilyGO T-Display-S3. No PC
companion: never add a feature that needs a script running on a PC.

- Try every change in the PC version first (`pc\build.ps1`, scripts in
  `pc\tests`), then compile for the board (`tools\hw.ps1 compile`, 10-15 min,
  run it in the background). Flash only when the owner says so.
- Buttons (pages.h): on main pages (MAIN_PAGES) upper tap = next main page,
  hold upper = menu; elsewhere lower tap next, hold lower previous / second
  action, upper tap open / do, hold upper back. Games: both buttons, hold both
  1 s to quit. Button timing stays at 700 / 300 / 250 ms.
- Passive by default. Anything that transmits (Fake hotspots) runs only after
  an on-screen confirm, every time.
- New detection signatures go in `firmware/AwayWatch/signatures.h` with a source
  and confidence in `docs/SIGNATURES.md`. Facts only: never copy code from
  GPL projects (SquachWatch, flock-you, Flipper firmware, pwngrid).
- Never write into files or commits: the owner's name or email, user-folder
  paths, PC names, WiFi names, their devices' MAC or IP addresses, phone model,
  home location. `awaywatch_config.h` (WiFi details) stays git-ignored; the
  owner types secrets themselves.
- Commit only when the owner asks, as "AwayWatch owner
  <owner@awaywatch.invalid>" with the clock in UTC. Never push unless asked.

# NARC controls

Start the game with
`powershell -ExecutionPolicy Bypass -File P:\Roberts Game Projects\recomps\PCPorts\narc-recomp\run_narc.ps1`.

An Xbox controller and the mouse and keyboard both work at the same time. They
feed the same pad, so you can switch mid-game without a menu or a key: a button
pressed on either counts, and stick movements from both add together.

The right column is the Xbox pad control each key presses. What that does depends
on the screen you're on (the game's own controls screen lists it).

| Mouse / key | Xbox pad | | Mouse / key | Xbox pad |
|---|---|---|---|---|
| **Mouse move** | Right stick (aim, camera) | | **Space** or Z | A |
| **Left click** | Right trigger (shoot) | | **E** or X | B |
| **Right click** | Left trigger | | **R** or C | X |
| **W A S D** | Left stick (move) | | **F**, V, wheel or middle click | Y |
| **Left Shift** | Left stick click | | **Q** or side button 1 | White |
| **Left Ctrl** | Right stick click | | **G** or side button 2 | Black |
| **Enter** or Esc | Start | | **Arrows** or 1 2 3 4 | D-pad (up right down left) |
| **Tab** or Backspace | Back | | **F9** | Free / recapture the mouse |

- **The mouse is captured** (hidden and kept in the window) while the game is in
  front. Press F9 to get the pointer back, and F9 again to capture it. While
  it's free, keys still work (with a simpler map: Z X C V = A B X Y, Q White,
  E Black, Enter Start, Backspace Back, WASD and arrows as above).
- **Taps register**: a quick key press or click is held at least 0.1 s, so the
  game sees it even when its frame rate is low.

## Tuning: `P:\Roberts Game Projects\recomps\PCPorts\narc-recomp\mkb.ini`

Edit it, then restart the game. Every setting and every key is in there with a
comment; the ones you're most likely to want:

| Setting | Default | What it does |
|---|---|---|
| `sens` | 1.0 | Aim speed: 2.0 turns twice as fast for the same hand movement |
| `invert_y` | 0 | 1 = mouse forward looks down |
| `full` | 12 | Mouse speed for a full-speed turn (lower = less hand movement) |
| `acc` | 1.0 | Above 1: slow movements finer, fast ones faster |
| `dz` | 0.18 | Smallest aim a mouse twitch gives; raise if tiny moves do nothing |
| `smooth_ms` | 50 | Aim smoothing; higher is smoother but lags more |
| `wheel` | y | What a wheel step presses (`none` to turn it off) |

Rebind by writing the pad control and up to four keys:
`b = E, X` or `right_trigger = mouse1, ctrl`. Mouse buttons are `mouse1` (left),
`mouse2` (right), `mouse3` (middle), `mouse4`/`mouse5` (side). Controls:
`a b x y black white start back left_thumb right_thumb left_trigger
right_trigger dpad_up/down/left/right left_stick_up/down/left/right
right_stick_up/down/left/right`.

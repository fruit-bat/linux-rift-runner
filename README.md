# Rift Runner

A side scrolling shooter with big, bold sprites. Fly through the five sections of the rift,
keeping the fuel up, picking power ups from the power bar, and sink the warship at the end.
Then round again, harder.

This is the Linux version of the game first written for the Raspberry Pi Pico 2 driving DVI
([pico-hstx-dvi](https://github.com/fruit-bat/pico-hstx-dvi), `apps/hstx_dvi_riftrunner`).
It is the same game, drawn by the GPU with SDL3 on Vulkan, with what the Pico couldn't do: the
ship, enemies and everything else redrawn as smooth vector art, sharp at any size; it
fills a screen of any shape, the play area widening to fit; the stars and hills behind are
layers that scroll smoothly at different speeds; the land is in true colour, with glowing rims,
rock that darkens with depth and lit windows in the city; explosions throw sparks, embers and smoke and
shake the screen, and rockets leave a trail of smoke; shots, the
beam, bullets and explosions glow, and there are scanlines, as on an old CRT monitor, if
wanted. More is planned (see [Plans](#plans)).

<p>
  <img src="images/title.png" width="48%" alt="The title, over the ridges going by, in a 16:9 window">
  <img src="images/city.png" width="48%" alt="Over the city, rockets on the roofs, a wave of darts going up in flames">
  <img src="images/fortress.png" width="48%" alt="Through the fortress, turrets above and below">
  <img src="images/warship.png" width="48%" alt="The warship, the beam charged up to fire at it">
</p>

## Building

Needs CMake, a C compiler, SDL3, FreeType, glslc (for the shaders), FluidSynth with a General MIDI
soundfont for the music and sounds, and a GPU with Vulkan. On Ubuntu 26.04:

```sh
sudo apt install build-essential cmake ninja-build pkg-config libsdl3-dev libsdl3-image-dev libfreetype-dev glslc libfluidsynth-dev fluid-soundfont-gm
cmake -B build -G Ninja
cmake --build build
./build/rift-runner
```

```
rift-runner [-f] [--novsync] [--scale n] [--crt] [--glow n] [--noglow] [--version]
  -f              start full screen (F11 changes it)
  --novsync       keep time by the clock, not the display
  --scale n       the window n times 640x480
  --crt           scanlines, as on an old monitor (F8 changes it)
  --glow n        how strong the halos round shots and explosions are,
                  0 for none to 1 for the most (0.4)
```

On a 60 Hz display the game keeps time with the display; on any other, by the clock.

The game is always 480 of its pixels high, and as wide as the window's shape makes it, from 640
(4:3) to 1152 (2.4:1): on a 16:9 screen about 852. Resize the window, or go full screen, and it
follows. It is drawn at a whole number of times its size and shrunk smoothly onto the window;
F10 shows whole-number pixels instead, sharp but perhaps with borders.
`RIFT_RUNNER_FPS=1` prints the frames a second every 5 seconds.

The soundfont is the first found of `FluidR3_GM.sf2`, `default-GM.sf2` and `TimGM6mb.sf2` in
`/usr/share/sounds/sf2`, or the one named by `RIFT_RUNNER_SF2`.

The high scores are kept in `~/.local/share/rift-runner/hiscores.txt`.

### A .deb installer

```sh
cmake --build build --target package
sudo apt install ./build/rift-runner_1.0.0_amd64.deb
```

It puts the game in `/usr/bin` with a menu entry, an icon and a man page (`man rift-runner`, from
`man/rift-runner.6.in`), and needs the SDL3, SDL3_image,
FluidSynth, FreeType and Vulkan libraries, which apt installs with it. It recommends a Vulkan
driver and `fluid-soundfont-gm`. The version is the one in `project()` in `CMakeLists.txt`, or
`-DRR_VERSION=x.y.z`; the maintainer is set with `-DRR_MAINTAINER="Name <email>"`. A .deb works
on the Ubuntu it was built on, or newer.

The GitHub build makes one on every run, kept with the run as `rift-runner-deb`. Pushing a tag
`v<version>` makes a release of that name with the .deb of that version on it:

```sh
git tag v1.0.0
git push origin v1.0.0
```

## Controls

| Keys                | Pad                       | Joystick         | Does                                       |
|---------------------|---------------------------|------------------|--------------------------------------------|
| Arrows or WASD      | D-pad or left stick       | Stick or hat     | Fly                                        |
| Z or space          | A (bottom)                | Button 1         | Fire. Hold it to charge the beam, and let go to fire it |
| M                   | B or X (right, left)      | Button 2         | Drop a bomb                                |
| C or shift          | Back, Y, or a shoulder    | Buttons 3 and 4  | Take the power up lit on the power bar     |
| Enter, Esc or P     | Start                     | Button 10        | The settings: in a game or the demo, it pauses with them |
| F11 or Alt+Enter    |                           |                  | Full screen or not                         |
| F9                  |                           |                  | Glow on or off                             |
| [ and ]             |                           |                  | Glow weaker, stronger, printing the --glow to start with |
| F8                  |                           |                  | Scanlines on or off                        |
| F10                 |                           |                  | Whole-number pixels (sharp, perhaps with borders), or fill the window |
| Ctrl+Q              |                           |                  | Quit                                       |

A pad is any controller SDL knows the layout of (Xbox, PlayStation, Switch and most others); any
other USB joystick, pad or arcade stick is read by its axes, hats and buttons. Up to four of each.

Fire or bomb starts a game. The settings are music on or off, the tune to fly to, the round a
game starts at (1 to 3), whether the demo game is heard, the controls, and a sound test. In the
settings the keyboard always works them, whatever the controls: arrows choose, Enter or space is
fire, Backspace is bomb and Esc goes back.

On the CONTROLS page every action has a column of keys and one of pad and joystick controls. Up and
down pick an action, left and right a column. Fire waits for a key, or for a button, stick or hat,
and adds it, taking it from any other action; bomb clears the column. They are kept in
`~/.local/share/rift-runner/controls.txt`.

## The game

- The land goes by on its own, made up as it comes. Hitting it, or anything flying, loses a ship.
- Five sections, each its own land and enemies: the ridges (rockets that take off as you come),
  the caverns (turrets on the floor and ceiling), the debris field (spinning meteors that break up),
  the city (rockets on the roofs, saucers that come after you) and the fortress (narrow
  passages and a lot of turrets). Then the warship.
- Fuel burns all the time. Shoot or bomb fuel tanks to fill up. With none left the ship drops.
- Shoot a whole wave of darts, or a red carrier, for a capsule. Each capsule lights the next
  power up on the bar, and select takes it. Each box says what taking it gives next, has a pip for
  each level taken, and goes dark once it can go no further:
  - SPEED, up to 4
  - BOMB drops one up as well as one down, then BIG BOMB blasts harder and wider
  - TWIN adds a shot up and forward, then TRIPLE one down and forward as well
  - LASER goes through things, then BIG LASER is thicker and hits twice as hard. TWIN and LASER
    replace each other.
  - DRONE, up to 2, following the ship and firing with it
  - ORB sits on the nose, stopping bullets and grinding down what it touches, then REAR ORB
    guards the tail too

  Losing a ship loses them all.
- The beam, charged by holding fire, goes through everything in its way, harder the longer it
  was charged.
- From the second time round, giants join in, drawn three times the size: jellyfish that drift in
  groups, squeezing to push themselves up and dropping stings; mosquitoes that hover then dart
  straight at the ship, three times; and wasps that come from behind, overtake, turn to sting and
  dive back past. A whole group shot leaves a capsule.
- The warship's core sits in its jaws behind three walls: shoot the walls away first, while its
  turrets fire at you. What fuel is left is counted into the score.
- An extra ship at 20000 points, and every 50000 after.

## Between games

The title over the ridges going by, the enemies and what they are worth, the giants, a demo game
played by the computer, how to fly, and the hall of fame.

## Scenarios and the test runner

A scenario (`tools/scenario.c`) presses the buttons for the game, to try something out or check
it still plays. The game itself runs one with no window shown and no sound, as fast as it goes,
saving the frames asked for as PNGs:

```sh
./build/rift-runner --scenario boss --frames 2000 --shots 1300,1380 --out frames
```

`--size 1920x1080` runs it as if in a window that size, for trying other shapes (1280x960 is
the usual). The test runner below always plays at 640 wide.

`build/rift-runner-test` runs one with no window, GPU or sound at all, printing how the game
goes: what the CI runs.

```sh
./build/rift-runner-test play 6000
```

Either way a run is the same every time. The modes are `attract` (no buttons pressed), `play` (a
game flown by the demo pilot), `tour` (as play, jumping to the next section every 10 seconds),
`boss` (as play, going straight to the warship), `manual` (charging and letting go of the beam,
bombs and some flying), `settings` (opens the settings on the title and tries a sound), `powers`
(takes power ups in turn, firing), `pause` (opens the settings in a game and changes the music),
`demoset` (opens the settings in the demo), `controls` (opens the controls, binds and clears) and `giants` (as play, sending in each kind of giant).
The score, lives, fuel and section are printed every 10 seconds of game time, and each ship lost
as it happens.

## The code

| Folder          | What                                                                    |
|-----------------|-------------------------------------------------------------------------|
| `src/game`      | The game, `rr_*`, from the Pico version                                 |
| `src/common`    | What the Pico games share: input, options, palette, high scores, the sequencer and sounds |
| `src/gfx`       | The frame's draw list (`gfx.h`), and what is left of the Pico's sprite renderer |
| `src/platform`  | The PC side: the window (`main.c`), the GPU (`render_gpu.c`), FluidSynth (`synth_fluid.c`) |
| `shaders`       | GLSL, compiled to SPIR-V by glslc and built into the program            |
| `assets/art`    | The vector art, an SVG a picture, built into the program                |
| `tools`         | The test runner and the scenarios                                       |

Two threads: the window, keys, pad and GPU in one, the game in the other. Each frame the game makes
a draw list and hands it over, waiting while it is turned into quads, which keeps the game at 60
frames a second.

### How it is drawn

- The game draws as it did on the Pico, mostly: its sprites' renderers are called for each row as
  they are added, and the runs of colour they draw are kept in the draw list. The pictures
  (`rr_art`) and the text are kept as pictures and characters instead, and the land, stars and
  hills are drawn by the GPU.
- Everything is a quad from one atlas texture: the pictures, put in the first time each is drawn,
  the font, and a white texel for the runs of colour. A frame is one draw call.
- Small text is the 8x8 font, pixel for pixel. The bigger text is DejaVu Sans Bold, drawn by
  FreeType into the same square cells at 16, 32 or 64 pixels, whichever is nearest its size on
  the screen, and filtered smoothly.
- They are drawn back to front in the order the Pico's renderer had: sprites added first in front,
  text and lines over what was added before them.
- First in the scene is the backdrop (`gfx_backdrop`, `shaders/backdrop.frag`): three layers of
  stars, and three of hills in the section's colour, worked out for every pixel by the GPU, each
  further layer slower, smaller and darker, with a glow along the horizon. The hills' colour goes
  over gently from one section to the next.
- Next is the land (`gfx_land`, `shaders/land.frag`): the game hands over the columns on the
  screen, each 16 pixels wide with its floor and ceiling heights at either edge, and the GPU works
  out every pixel. Along the surface a bright rim with a hot edge that glows a little; under it
  rock, lit near the top and darker deeper down, with soft strata and a fine grain; lit windows
  in the city that glow. The edges are smooth at any size. Collisions use the columns, as before.
- The pictures are vector art (`assets/art/<name>.svg`), put in the program when it is built and
  drawn by SDL3_image at the scene's own resolution, again whenever the window's scale changes,
  all before play so none is drawn in the middle of it. Each SVG's viewBox is the old pixel art's
  grid (the ship's is `0 0 32 14`), so it is the same size and shape in play. Copies turned or
  flipped (the meteor's 16 turns, the wasp facing left, turrets on the ceiling) are the same SVG
  with a transform, named in `name_all` in `src/game/rr_gfx.c`. A picture with no SVG is drawn
  from its pixel art. Write gradients' coordinates as percentages (`y2="100%"`): the SVG reader
  in SDL3_image gets plain numbers wrong. `build/rift-runner-art sheet.png` saves every picture,
  pixel art and vector art side by side.
- Particles and shaking come from events the game sends (`gfx_fx`): an explosion of a size, a
  hit, a puff of smoke, a shake. The renderer has its own random numbers for them, so
  play is just the same without them. Each particle is kept where it is in the world, so it goes
  by with the land. Sparks are drawn out along the way they fly, and all are drawn smoothly from a
  soft dot or a ring, over the sprites and under the text. The score and power bar are fixed
  (`gfx_fixed`), so they stay still while the rest shakes.
- The scene is drawn at a whole number of times the game's size, as big as the window. What glows
  (`gfx_glow`) is drawn into a second target too, which is shrunk and blurred three times, for a near
  halo, a far one and a wide one, all added back. The scanlines are drawn with them, into the picture that
  goes to the window.

## Plans

Done: the draw list, the GPU renderer, glow, scanlines, a play area as wide as the screen, the
stars and hills in layers, particles and shaking, the land in true colour, and vector art for
every picture.

## Licence

MIT, see [LICENSE](LICENSE). The 8x8 font (`src/gfx/font_inv.c`) is from Viznut's unscii,
public domain. The bigger text is DejaVu Sans Bold (`assets/fonts/`), under the Bitstream Vera
licence, see [assets/fonts/LICENSE-DejaVu.txt](assets/fonts/LICENSE-DejaVu.txt).

# Adding a game

Put one `.cpp` file in a folder of `src/games/`. Nothing else has to change: the constant at its end adds it to the Games launcher, with its settings, scores and pause menu.

This is [`CatchGame.cpp`](CatchGame.cpp), a complete game. Copy it to `src/games/arcade/CatchGame.cpp` and build. The PC tests compile and play this same file.

```cpp
#include "../framework/Game.h"

namespace cyborg {

namespace {

class CatchGame : public Game {
 public:
  void start() override {
    basket = static_cast<float>(width()) / 2;
    lives = 3;
    star = nextStar();
  }

  // Runs 60 times a second, however long a picture takes. dt is always 1/60.
  void update(float dt) override {
    if (touch().isDown) basket = mix(basket, touch().position.x, easing(dt, 0.04f));
    star.y += speed() * dt;
    if (star.y > height() - 70 && std::fabs(star.x - basket) < 45) {
      addScore(10);
      audio().play(sounds::coin);
      star = nextStar();
    } else if (star.y > height()) {
      audio().play(sounds::hurt);
      star = nextStar();
      if (--lives == 0) finish("The sky is empty");
    }
  }

  void draw(Painter& painter) override {
    painter.gradient(0, height(), rgb(0x0A1030), rgb(0x2A1A4A));
    painter.fillCircle(star.x, star.y, 11, paint::yellow);
    painter.fillRounded(static_cast<int>(basket) - 40, height() - 65, 80, 18, 9, paint::cyan);
    drawHud(painter, std::to_string(score()), std::to_string(lives) + " lives");
  }

 private:
  float speed() const { return (option("speed") == 0 ? 150.0f : 230.0f) + static_cast<float>(score()) * 0.6f; }
  Vec2 nextStar() { return {random().between(60, static_cast<float>(width()) - 60), 60}; }

  Vec2 star;
  float basket = 0;
  int lives = 3;
};

const GameRegistration registration({"catch", "Star Catcher", icons::star, GameCategory::Arcade, 200,
                                     "Catch the falling stars.", "Slide a finger to move the basket.",
                                     ScoreKind::Points, {}, false, false, {{"speed", "Speed", {"Slow", "Fast"}}},
                                     [] { return std::make_unique<CatchGame>(); }});

}  // namespace

}  // namespace cyborg
```

## The parts

| You write | The framework does |
|---|---|
| `start()` | Creates the object and calls this for a new game and for every restart |
| `update(dt)` | Calls it at a fixed rate, 60 times a second unless you choose otherwise, on any hardware |
| `draw(painter)` | Calls it as often as the watch manages, and sends the picture to the display |
| `finish("…")` | Shows the text, the score and the place among the best five |
| `save(json)`, `load(json)` | Stores the game when the player leaves; set `canSave` in the registration |
| `onPause()`, `onResume()` | Pause sign, BOOT, alerts and screen-off are handled for you; stop lasting engine tones in `onPause()` |
| `statusLine()` | Shown in the pause menu |

## The registration, in order

`id` (at most 10 letters, the first 7 different from every other game), name, icon, category, position within the category, description, controls, score kind (`None`, `Points`, `Distance`, `Time`, `Strokes`), view, uses tilt, can be saved, options, factory function, and optionally the key of an option such as `"track"` whose choices keep separate scores.

The **view** is `{isWide, scale, stepsPerSecond}`. `{true, 2}` means held sideways and drawn at half the resolution, which leaves four times as much time for each pixel. Use `width()` and `height()` instead of fixed numbers. The screen's corners are rounded with a radius of about 95 pixels (47 at scale 2), and the pause sign takes the top centre.

## Building blocks

| Need | Use |
|---|---|
| Touch | `touch().isDown`, `.pressed`, `.released`, `.tapped`, `.swipe`, `.position`, `.start`, `.moved` |
| Sticks and buttons | `VirtualStick`, `VirtualButton`; one finger at a time |
| Tilt | `tilt().steer()` and `tilt().pull()`, or both as `tilt().lean()`, −1 to 1, filtered, calibrated and with the player's settings applied. `TiltProfile` at the end of `GameInfo` sets the angle for full effect and how fine the middle is |
| Drawing | `Painter`: boxes, circles, lines, polygons, gradients, sprites from text, text and icons |
| 3D | `Scene3D`, `Camera` and `Mesh` in `src/graphics/Scene3D.h`: flat polygons, near clipping, depth order, haze |
| Mathematics | `Vec2`, `Vec3`, `Rotation`, `Box`, `mix`, `approach`, `easing`, collision tests in `src/graphics/Vectors.h` |
| Worlds | `TileMap` (from text, with collisions), `SpatialGrid`, `Pool<T, N>`, `Particles` |
| Sound | `audio().play(sounds::coin)` or your own `Sound`; `setTone` for engines; `startTune(tunes::chase)` |
| Chance | `random()`; or your own `GameRandom(seed)` for a world that must be the same every time |
| Settings | `option("speed")` gives the index of the chosen value |
| Files | `loadAsset("levels.txt", accept)` offers `Games/<id>/levels.txt` from the card, from internal storage and from the firmware, until `accept` returns true. Put the file into `data/files/Games/<id>` and run `tools/pack_data.py` |

## Rules worth keeping

1. Change the game in `update()` only, never in `draw()`.
2. Do not allocate memory in every step: use `Pool` and vectors that keep their size.
3. Never use the display, the IMU or the audio hardware directly. The framework shares them with alarms and the rest of the system.
4. Keep large tables in PSRAM with `LargeVector<T>`.
5. Treat files from the card and saved games as untrusted: clamp every number.

For a larger simulation, put the model in its own class that knows nothing about the screen, as `FlightModel`, `SpaceModel`, `SailModel` and the strategy models do. That is what makes them testable.

## Testing it

The PC tests find a new game by themselves. They play every game with random touches and tilt, save and reload it, feed it broken level files and check that nothing is drawn outside the picture:

```sh
GAME=catch ./unit everyGame                                        # Just one game
GAME=catch SECONDS_IN=20 GAME_PICTURES=/tmp ./unit gamePictures    # A picture after 20 seconds
GAME_COSTS=1 ./unit gameCosts                                      # How it compares with the others
```

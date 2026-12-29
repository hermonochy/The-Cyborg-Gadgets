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

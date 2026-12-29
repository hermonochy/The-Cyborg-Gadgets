#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr float paddleWidth = 84, paddleHeight = 12, ballRadius = 8;
constexpr float playerY = 430, rivalY = 62;
constexpr float startSpeed = 240, fastest = 720;

class PongGame : public Game {
 public:
  void start() override {
    difficulty = option("level");
    goal = option("goal") == 0 ? 5 : option("goal") == 1 ? 7 : 11;
    playerGoals = rivalGoals = 0;
    player = rival = width() / 2.0f;
    playerSpeed = 0;
    trail.clear();
    serve(true);
  }

  void update(float dt) override {
    const float before = player;
    if (touch().isDown) player = mix(player, touch().position.x, easing(dt, 0.015f));
    player = std::clamp(player, paddleWidth / 2 + 14, width() - paddleWidth / 2 - 14);
    playerSpeed = mix(playerSpeed, (player - before) / dt, 0.3f);
    moveRival(dt);
    flash = std::max(0.0f, flash - dt * 3);
    if (pauseLeft > 0) {
      pauseLeft -= dt;
      return;
    }
    if (trail.isFull()) trail.removeIf([first = &trail[0]](const Vec2& item) { return &item == first; });
    trail.add(ball);
    // Short pieces, so that the ball cannot pass through a paddle however fast it is.
    const int pieces = 1 + static_cast<int>(velocity.length() * dt / ballRadius);
    for (int piece = 0; piece < pieces && pauseLeft <= 0; ++piece) advanceBall(dt / pieces);
  }

  void draw(Painter& painter) override {
    painter.clear(paint::night);
    for (int x = 24; x < width() - 20; x += 24) painter.fillBox(x, 244, 12, 3, paint::slate);
    painter.text(width() / 2, 160, std::to_string(rivalGoals), fonts::numberLarge, shade(paint::pink, 0.35f + flash * 0.3f), Align::Center);
    painter.text(width() / 2, 270, std::to_string(playerGoals), fonts::numberLarge, shade(paint::cyan, 0.35f + flash * 0.3f), Align::Center);
    for (size_t index = 0; index < trail.size(); ++index) {
      painter.fillCircle(trail[index].x, trail[index].y, ballRadius * (static_cast<float>(index) / 10), shade(paint::white, 0.05f * index));
    }
    painter.fillCircle(ball.x, ball.y, ballRadius, paint::white);
    painter.fillRounded(static_cast<int>(rival - paddleWidth / 2), static_cast<int>(rivalY - paddleHeight / 2), static_cast<int>(paddleWidth), static_cast<int>(paddleHeight), 6, paint::pink);
    painter.fillRounded(static_cast<int>(player - paddleWidth / 2), static_cast<int>(playerY - paddleHeight / 2), static_cast<int>(paddleWidth), static_cast<int>(paddleHeight), 6, paint::cyan);
    drawHud(painter, "", std::to_string(rally), paint::fog);
  }

  std::string statusLine() const override { return "You " + std::to_string(playerGoals) + ", watch " + std::to_string(rivalGoals); }

 private:
  void serve(bool towardsPlayer) {
    ball = {width() / 2.0f, 245};
    const float angle = random().between(-0.5f, 0.5f);
    const float speed = startSpeed + 40 * static_cast<float>(difficulty);
    velocity = {std::sin(angle) * speed, std::cos(angle) * speed * (towardsPlayer ? 1.0f : -1.0f)};
    pauseLeft = 0.8f;
    rally = 0;
    aimError = random().between(-1, 1);
    trail.clear();
  }

  // The rival works out where the ball will arrive, wall bounces included, but only sees and moves as well as its level allows.
  void moveRival(float dt) {
    static constexpr float speeds[] = {150, 230, 340}, errors[] = {46, 30, 16}, sights[] = {200, 290, 420};
    float target = width() / 2.0f;
    if (velocity.y < 0 && ball.y < sights[difficulty]) {
      const float arrival = ball.x + velocity.x * (ball.y - rivalY) / -velocity.y, span = width() - 2 * ballRadius;
      const float folded = std::fabs(std::remainder(arrival - ballRadius, 2 * span));
      target = folded + ballRadius + aimError * errors[difficulty];
    }
    rival = std::clamp(approach(rival, target, speeds[difficulty] * dt), paddleWidth / 2 + 14, width() - paddleWidth / 2 - 14);
  }

  void advanceBall(float dt) {
    ball += velocity * dt;
    if ((ball.x < ballRadius && velocity.x < 0) || (ball.x > width() - ballRadius && velocity.x > 0)) {
      velocity.x = -velocity.x;
      audio().play(sounds::tick);
    }
    if (velocity.y > 0 && hits(player, playerY)) bounce(player, playerSpeed, -1);
    if (velocity.y < 0 && hits(rival, rivalY)) bounce(rival, 0, 1);
    if (ball.y > height() + 20 || ball.y < -20) {
      const bool isPlayers = ball.y < 0;
      isPlayers ? ++playerGoals : ++rivalGoals;
      if (isPlayers) addScore(20 * (difficulty + 1));
      flash = 1;
      audio().play(isPlayers ? sounds::win : sounds::hurt);
      if (playerGoals >= goal) return finish("You win " + std::to_string(playerGoals) + " to " + std::to_string(rivalGoals));
      if (rivalGoals >= goal) return finish("The watch wins " + std::to_string(rivalGoals) + " to " + std::to_string(playerGoals));
      serve(!isPlayers);
    }
  }

  bool hits(float paddle, float y) const {
    return circleTouchesBox(ball, ballRadius, {paddle - paddleWidth / 2, y - paddleHeight / 2, paddleWidth, paddleHeight});
  }

  void bounce(float paddle, float paddleSpeed, float direction) {
    const float offset = std::clamp((ball.x - paddle) / (paddleWidth / 2), -1.0f, 1.0f);
    const float speed = std::min(fastest, velocity.length() * 1.045f + 4);
    const float angle = std::clamp(offset * 0.95f + paddleSpeed * 0.0004f, -1.1f, 1.1f);
    velocity = {std::sin(angle) * speed, std::cos(angle) * speed * direction};
    ++rally;
    if (direction < 0) addScore(1 + difficulty);
    aimError = random().between(-1, 1);
    audio().play({Wave::Triangle, 380 + speed * 0.4f, 380 + speed * 0.4f, 0.06f, 0.5f});
  }

  int difficulty = 1, goal = 7, playerGoals = 0, rivalGoals = 0, rally = 0;
  float player = 0, rival = 0, playerSpeed = 0, pauseLeft = 0, aimError = 0, flash = 0;
  Vec2 ball, velocity;
  Pool<Vec2, 10> trail;
};

const GameRegistration registration({"pong", "Rebound", icons::pingPong, GameCategory::Arcade, 20,
                                     "Table tennis against the watch. The ball gets faster with every return.",
                                     "Slide a finger anywhere to move the blue bat. Where the ball meets the bat decides its new direction, and moving while you hit it "
                                     "adds some more. Goals and returns count more against a stronger opponent.",
                                     ScoreKind::Points, {}, false, false,
                                     {{"level", "Opponent", {"Easy", "Normal", "Hard"}, 1}, {"goal", "Goals to win", {"5", "7", "11"}, 1}},
                                     [] { return std::make_unique<PongGame>(); }});

}  // namespace

}  // namespace cyborg

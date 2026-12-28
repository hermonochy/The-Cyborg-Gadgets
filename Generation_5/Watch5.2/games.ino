// Includes: Shooter, Snake, Flappy Bird, Geometry Dash

void games() {
  int selected = 0;
  const char* gameList[] = {"Space Invaders", "Snake", "Car Race", "Geometry Dash", "Flight Sim"};
  
  while (true) {
    display.fillScreen(colourBG);
    display.drawLine(0, 0, SCREEN_WIDTH, 0, colourTEXT);
    display.drawLine(0, 10, SCREEN_WIDTH, 10, colourTEXT);

    display.setTextSize(1);
    display.setCursor(2, 2);
    display.print("Arcade Games");
    
    display.setTextSize(1);
    for (int i = 0; i < 5; i++) {
      display.setCursor(15, 18 + (i * 9));
      if (i == selected) {
        display.setTextColor(colourBG);
        display.fillRect(10, 17 + (i * 9), 108, 10, colourTEXT);
        display.print(gameList[i]);
        display.setTextColor(colourTEXT);
      } else {
        display.print(gameList[i]);
      }
    }
    
    display.display();
    delay(50);
    
    if (button_is_pressed(btn5)) {
      selected = (selected + 1) % 5;
      delay(100);
    }
    else if (button_is_pressed(btn1)) {
      selected = (selected - 1 + 5) % 5;
      delay(100);
    }
    else if (button_is_pressed(btn4)) {
      switch (selected) {
        case 0:
          spaceInvaders();
          break;
        case 1:
          snake();
          break;
        case 2:
          carRacer();
          break;
        case 3:
          geometryDash();
          break;
        case 4:
          flightSim();
          break;
      }
    }
    if (button_is_pressed(btn8, true)) return;
  }
}

void spaceInvaders() {
  const uint16_t BG = display.color565(4, 7, 20);
  const uint16_t WHITE = display.color565(245, 245, 255);
  const uint16_t CYAN = display.color565(40, 220, 255);
  const uint16_t PURPLE = display.color565(175, 65, 255);
  const uint16_t RED = display.color565(255, 55, 85);
  const uint16_t GREEN = display.color565(55, 255, 145);
  const uint16_t YELLOW = display.color565(255, 210, 60);

  float playerX = 80;
  int lives = 3;
  int score = 0;
  int wave = 1;

  float enemyX[6];
  float enemyY[6];
  bool enemyAlive[6];

  float bulletX[10];
  float bulletY[10];
  bool bulletActive[10];

  float enemyBulletX[6];
  float enemyBulletY[6];
  bool enemyBulletActive[6];

  int starX[25];
  float starY[25];

  for (int i = 0; i < 25; i++) {
    starX[i] = random(0, 160);
    starY[i] = random(0, 80);
  }

  for (int i = 0; i < 10; i++) bulletActive[i] = false;

  for (int i = 0; i < 6; i++) {
    enemyX[i] = 15 + i * 25;
    enemyY[i] = -random(10, 60);
    enemyAlive[i] = true;
    enemyBulletActive[i] = false;
  }

  float enemyDirection = 1;
  float shieldEnergy = 100;
  float invincible = 0;

  unsigned long last = millis();
  unsigned long lastShot = 0;
  unsigned long lastEnemyShot = 0;

  while (true) {
    unsigned long now = millis();
    float dt = (now - last) * 0.001f;

    if (dt < 0.033f) {
      delay(1);
      continue;
    }

    last = now;
    dt = constrain(dt, 0.001f, 0.08f);

    if (button_is_pressed(btn5)) return;

    if (lives <= 0) {
      display.fillScreen(BG);
      display.setTextSize(2);
      display.setTextColor(RED);
      display.setCursor(25, 10);
      display.print("GAME OVER");

      display.setTextSize(1);
      display.setTextColor(WHITE);
      display.setCursor(40, 39);
      display.print("SCORE ");
      display.print(score);

      display.setTextColor(CYAN);
      display.setCursor(20, 62);
      display.print("BTN7 TO RESTART");
      display.display();

      if (button_is_pressed(btn7)) {
        lives = 3;
        score = 0;
        wave = 1;
        shieldEnergy = 100;
        invincible = 0;
        playerX = 80;

        for (int i = 0; i < 10; i++) bulletActive[i] = false;

        for (int i = 0; i < 6; i++) {
          enemyX[i] = 15 + i * 25;
          enemyY[i] = -random(10, 60);
          enemyAlive[i] = true;
          enemyBulletActive[i] = false;
        }
      }

      continue;
    }

    bool left = button_is_pressed(btn1);
    bool right = button_is_pressed(btn3);
    bool shoot = button_is_pressed(btn2);
    bool rapid = button_is_pressed(btn4);
    bool shield = button_is_pressed(btn7) && shieldEnergy > 0;

    if (left) playerX -= 95 * dt;
    if (right) playerX += 95 * dt;

    playerX = constrain(playerX, 9.0f, 151.0f);

    if (shield) shieldEnergy -= 35 * dt;
    else shieldEnergy += 12 * dt;

    shieldEnergy = constrain(shieldEnergy, 0.0f, 100.0f);
    invincible = max(0.0f, invincible - dt);

    if ((shoot || rapid) &&
        now - lastShot > (rapid ? 110 : 230)) {
      for (int i = 0; i < 10; i++) {
        if (!bulletActive[i]) {
          bulletActive[i] = true;
          bulletX[i] = playerX;
          bulletY[i] = 59;
          lastShot = now;
          break;
        }
      }
    }

    for (int i = 0; i < 10; i++) {
      if (!bulletActive[i]) continue;

      bulletY[i] -= 155 * dt;

      if (bulletY[i] < 0) bulletActive[i] = false;
    }

    enemyDirection = sinf(now * 0.001f * (0.7f + wave * 0.1f));

    int remaining = 0;

    for (int i = 0; i < 6; i++) {
      if (!enemyAlive[i]) continue;

      remaining++;

      enemyY[i] += (5 + wave * 1.5f) * dt;

      if (enemyY[i] > 65) {
        enemyY[i] = -15;
        lives--;
      }

      for (int j = 0; j < 10; j++) {
        if (!bulletActive[j]) continue;

        float ex = enemyX[i] + enemyDirection * 12;

        if (fabsf(bulletX[j] - ex) < 8 &&
            fabsf(bulletY[j] - enemyY[i]) < 7) {
          bulletActive[j] = false;
          enemyAlive[i] = false;
          score += 100;
          break;
        }
      }
    }

    if (remaining == 0) {
      wave++;

      for (int i = 0; i < 6; i++) {
        enemyX[i] = 15 + i * 25;
        enemyY[i] = -random(10, 70);
        enemyAlive[i] = true;
        enemyBulletActive[i] = false;
      }

      shieldEnergy = min(100.0f, shieldEnergy + 25);
    }

    if (now - lastEnemyShot > max(350, 1300 - wave * 90)) {
      int chosen = random(0, 6);

      if (enemyAlive[chosen] && !enemyBulletActive[chosen]) {
        enemyBulletActive[chosen] = true;
        enemyBulletX[chosen] = enemyX[chosen] + enemyDirection * 12;
        enemyBulletY[chosen] = enemyY[chosen];
        lastEnemyShot = now;
      }
    }

    for (int i = 0; i < 6; i++) {
      if (!enemyBulletActive[i]) continue;

      enemyBulletY[i] += (45 + wave * 5) * dt;

      if (enemyBulletY[i] > 80) {
        enemyBulletActive[i] = false;
        continue;
      }

      if (fabsf(enemyBulletX[i] - playerX) < 8 &&
          fabsf(enemyBulletY[i] - 67) < 8) {
        enemyBulletActive[i] = false;

        if (!shield && invincible <= 0) {
          lives--;
          invincible = 1.5f;
        }
      }
    }

    display.fillScreen(BG);

    for (int i = 0; i < 25; i++) {
      starY[i] += (12 + i % 4 * 8) * dt;

      if (starY[i] > 80) {
        starY[i] = 0;
        starX[i] = random(0, 160);
      }

      display.drawPixel(
        starX[i],
        (int)starY[i],
        i % 3 == 0 ? CYAN : WHITE
      );
    }

    for (int i = 0; i < 6; i++) {
      if (!enemyAlive[i]) continue;

      int ex = enemyX[i] + enemyDirection * 12;
      int ey = enemyY[i];

      if (ey < 0 || ey > 80) continue;

      uint16_t color = i % 2 ? PURPLE : RED;

      display.fillTriangle(
        ex, ey + 6,
        ex - 8, ey - 5,
        ex + 8, ey - 5,
        color
      );

      display.fillRect(ex - 3, ey - 4, 6, 4, BG);
      display.drawPixel(ex - 6, ey + 1, YELLOW);
      display.drawPixel(ex + 6, ey + 1, YELLOW);
    }

    for (int i = 0; i < 10; i++) {
      if (!bulletActive[i]) continue;

      display.drawFastVLine(
        (int)bulletX[i],
        (int)bulletY[i],
        5,
        CYAN
      );
    }

    for (int i = 0; i < 6; i++) {
      if (!enemyBulletActive[i]) continue;

      display.fillCircle(
        (int)enemyBulletX[i],
        (int)enemyBulletY[i],
        2,
        RED
      );
    }

    if (invincible <= 0 || (now / 100) % 2 == 0) {
      int px = playerX;

      display.fillTriangle(
        px, 58,
        px - 9, 73,
        px + 9, 73,
        CYAN
      );

      display.fillTriangle(
        px, 61,
        px - 3, 69,
        px + 3, 69,
        WHITE
      );

      display.fillTriangle(
        px - 4, 72,
        px - 1, 72,
        px - 2, 78,
        YELLOW
      );

      display.fillTriangle(
        px + 1, 72,
        px + 4, 72,
        px + 2, 78,
        YELLOW
      );
    }

    if (shield) {
      display.drawCircle(playerX, 67, 13, CYAN);
      display.drawCircle(playerX, 67, 14, PURPLE);
    }

    display.fillRoundRect(2, 2, 156, 12, 3, BG);

    display.setTextSize(1);
    display.setTextColor(WHITE);
    display.setCursor(5, 4);
    display.print("S");
    display.print(score);

    display.setTextColor(CYAN);
    display.setCursor(65, 4);
    display.print("W");
    display.print(wave);

    display.setTextColor(RED);
    display.setCursor(125, 4);
    display.print("HP");
    display.print(lives);

    display.fillRect(50, 16, 60, 3, BG);
    display.fillRect(
      50, 16,
      (int)(shieldEnergy * 0.6f),
      3,
      GREEN
    );

    display.display();
  }
}

void snake() {
  const int CELL = 4;
  const int COLS = 40;
  const int ROWS = 20;
  const int MAX_LENGTH = COLS * ROWS;

  const uint16_t BG = display.color565(7, 11, 23);
  const uint16_t BG_ALT = display.color565(10, 16, 30);
  const uint16_t CYAN = display.color565(35, 225, 255);
  const uint16_t HEAD = display.color565(180, 255, 255);
  const uint16_t TAIL = display.color565(35, 105, 190);
  const uint16_t FOOD = display.color565(255, 55, 125);
  const uint16_t FOOD_LIGHT = display.color565(255, 170, 205);
  const uint16_t WHITE = display.color565(245, 248, 255);
  const uint16_t MUTED = display.color565(105, 125, 160);
  const uint16_t PANEL = display.color565(14, 22, 42);
  const uint16_t GREEN = display.color565(65, 255, 150);
  const uint16_t RED = display.color565(255, 65, 90);

  static uint8_t snakeX[MAX_LENGTH];
  static uint8_t snakeY[MAX_LENGTH];

  int length = 5;
  int direction = 2;
  int nextDirection = 2;

  int foodX = 28;
  int foodY = 10;

  int score = 0;
  int bestScore = 0;

  int baseSpeed = 125;
  int moveInterval = baseSpeed;

  bool dead = false;
  bool paused = false;
  bool won = false;

  bool previousPause = false;
  bool previousUp = false;
  bool previousSpeedUp = false;
  bool previousSpeedDown = false;

  unsigned long lastMove = millis();
  unsigned long lastFrame = millis();

  for (int i = 0; i < length; i++) {
    snakeX[i] = 12 - i;
    snakeY[i] = 10;
  }

  while (true) {
    unsigned long now = millis();

    if (now - lastFrame < 25) {
      delay(1);
      continue;
    }

    lastFrame = now;

    if (button_is_pressed(btn5)) return;

    bool left = button_is_pressed(btn1);
    bool up = button_is_pressed(btn2);
    bool right = button_is_pressed(btn3);
    bool down = button_is_pressed(btn6);
    bool pauseButton = button_is_pressed(btn7);
    bool speedUp = button_is_pressed(btn4);
    bool speedDown = button_is_pressed(btn8);

    if (dead || won) {
      if (up && !previousUp) {
        length = 5;
        direction = 2;
        nextDirection = 2;

        score = 0;
        dead = false;
        won = false;
        paused = false;

        foodX = 28;
        foodY = 10;

        for (int i = 0; i < length; i++) {
          snakeX[i] = 12 - i;
          snakeY[i] = 10;
        }

        lastMove = now;
      }
    } else {
      if (pauseButton && !previousPause) {
        paused = !paused;
        lastMove = now;
      }

      if (speedUp && !previousSpeedUp) {
        baseSpeed = max(45, baseSpeed - 10);
      }

      if (speedDown && !previousSpeedDown) {
        baseSpeed = min(250, baseSpeed + 10);
      }

      moveInterval = max(35, baseSpeed - score * 2);

      if (!paused) {
        if (up && direction != 1) {
          nextDirection = 0;
        } else if (down && direction != 0) {
          nextDirection = 1;
        } else if (right && direction != 3) {
          nextDirection = 2;
        } else if (left && direction != 2) {
          nextDirection = 3;
        }

        if (now - lastMove >= (unsigned long)moveInterval) {
          lastMove = now;
          direction = nextDirection;

          int newX = snakeX[0];
          int newY = snakeY[0];

          if (direction == 0) newY--;
          if (direction == 1) newY++;
          if (direction == 2) newX++;
          if (direction == 3) newX--;

          if (newX < 0 || newX >= COLS ||
              newY < 0 || newY >= ROWS) {
            dead = true;
          } else {
            bool eating = newX == foodX && newY == foodY;

            int collisionLength = eating ? length : length - 1;

            for (int i = 0; i < collisionLength; i++) {
              if (snakeX[i] == newX && snakeY[i] == newY) {
                dead = true;
                break;
              }
            }

            if (!dead) {
              if (eating && length < MAX_LENGTH) {
                length++;
                score += 10;

                if (score > bestScore) {
                  bestScore = score;
                }
              }

              for (int i = length - 1; i > 0; i--) {
                snakeX[i] = snakeX[i - 1];
                snakeY[i] = snakeY[i - 1];
              }

              snakeX[0] = newX;
              snakeY[0] = newY;

              if (eating) {
                if (length >= MAX_LENGTH) {
                  won = true;
                } else {
                  bool validFood = false;
                  int attempts = 0;

                  while (!validFood && attempts < 2000) {
                    attempts++;

                    foodX = random(0, COLS);
                    foodY = random(0, ROWS);

                    validFood = true;

                    for (int i = 0; i < length; i++) {
                      if (snakeX[i] == foodX &&
                          snakeY[i] == foodY) {
                        validFood = false;
                        break;
                      }
                    }
                  }

                  if (!validFood) {
                    int start = random(0, MAX_LENGTH);

                    for (int n = 0; n < MAX_LENGTH; n++) {
                      int index = (start + n) % MAX_LENGTH;

                      int candidateX = index % COLS;
                      int candidateY = index / COLS;

                      bool occupied = false;

                      for (int i = 0; i < length; i++) {
                        if (snakeX[i] == candidateX &&
                            snakeY[i] == candidateY) {
                          occupied = true;
                          break;
                        }
                      }

                      if (!occupied) {
                        foodX = candidateX;
                        foodY = candidateY;
                        validFood = true;
                        break;
                      }
                    }
                  }
                }
              }
            }
          }
        }
      }
    }

    previousPause = pauseButton;
    previousUp = up;
    previousSpeedUp = speedUp;
    previousSpeedDown = speedDown;

    display.fillScreen(BG);

    for (int y = 0; y < ROWS; y++) {
      for (int x = 0; x < COLS; x++) {
        if ((x + y) % 2 == 0) {
          display.fillRect(
            x * CELL,
            y * CELL,
            CELL,
            CELL,
            BG_ALT
          );
        }
      }
    }

    if (!dead && !won) {
      bool pulse = (now / 180) % 2 == 0;

      display.fillRect(
        foodX * CELL,
        foodY * CELL,
        CELL,
        CELL,
        pulse ? FOOD_LIGHT : FOOD
      );

      display.drawPixel(
        foodX * CELL + 1,
        foodY * CELL + 1,
        WHITE
      );
    }

    for (int i = length - 1; i >= 0; i--) {
      int px = snakeX[i] * CELL;
      int py = snakeY[i] * CELL;

      if (i == 0) {
        display.fillRect(
          px,
          py,
          CELL,
          CELL,
          HEAD
        );

        if (direction == 0) {
          display.drawPixel(px + 1, py, BG);
          display.drawPixel(px + 2, py, BG);
        } else if (direction == 1) {
          display.drawPixel(px + 1, py + 3, BG);
          display.drawPixel(px + 2, py + 3, BG);
        } else if (direction == 2) {
          display.drawPixel(px + 3, py + 1, BG);
          display.drawPixel(px + 3, py + 2, BG);
        } else {
          display.drawPixel(px, py + 1, BG);
          display.drawPixel(px, py + 2, BG);
        }
      } else {
        uint16_t segmentColor;

        if (i < 4) {
          segmentColor = CYAN;
        } else if (i < 12) {
          segmentColor = display.color565(25, 180, 235);
        } else if (i < 25) {
          segmentColor = display.color565(30, 145, 215);
        } else {
          segmentColor = TAIL;
        }

        display.fillRect(
          px,
          py,
          CELL,
          CELL,
          segmentColor
        );

        display.drawPixel(
          px,
          py,
          BG
        );
      }
    }

    display.fillRoundRect(2, 2, 68, 13, 3, PANEL);

    display.setTextSize(1);
    display.setTextColor(CYAN);
    display.setCursor(5, 5);
    display.print("S ");
    display.print(score);

    display.fillRoundRect(91, 2, 67, 13, 3, PANEL);

    display.setTextColor(WHITE);
    display.setCursor(95, 5);
    display.print("BEST ");
    display.print(bestScore);

    if (paused) {
      display.fillRoundRect(
        31, 25, 98, 32, 5, PANEL
      );

      display.drawRoundRect(
        31, 25, 98, 32, 5, CYAN
      );

      display.setTextSize(2);
      display.setTextColor(WHITE);
      display.setCursor(43, 33);
      display.print("PAUSED");
    }

    if (dead || won) {
      display.fillRoundRect(
        15, 19, 130, 43, 6, PANEL
      );

      display.drawRoundRect(
        15, 19, 130, 43, 6,
        won ? GREEN : RED
      );

      display.setTextSize(2);
      display.setTextColor(won ? GREEN : RED);

      if (won) {
        display.setCursor(51, 23);
        display.print("YOU WIN");
      } else {
        display.setCursor(35, 23);
        display.print("GAME OVER");
      }

      display.setTextSize(1);
      display.setTextColor(WHITE);
      display.setCursor(43, 45);
      display.print("SCORE ");
      display.print(score);

      display.setTextColor(CYAN);
      display.setCursor(34, 67);
      display.print("BTN2 RESTART");
    }

    display.display();
  }
}

void carRacer() {
  const uint16_t BG = display.color565(8, 12, 25);
  const uint16_t ROAD = display.color565(35, 39, 52);
  const uint16_t GRASS = display.color565(20, 65, 45);
  const uint16_t WHITE = display.color565(240, 245, 255);
  const uint16_t CYAN = display.color565(40, 220, 255);
  const uint16_t RED = display.color565(255, 55, 75);
  const uint16_t YELLOW = display.color565(255, 200, 45);
  const uint16_t BLUE = display.color565(45, 110, 255);

  float playerX = 0;
  float speed = 0;
  float distance = 0;
  float curve = 0;
  float roadOffset = 0;
  int damage = 0;
  int score = 0;
  bool gameOver = false;

  float carsX[5];
  float carsZ[5];

  for (int i = 0; i < 5; i++) {
    carsX[i] = random(-1, 2) * 0.65f;
    carsZ[i] = 100 + i * 90;
  }

  unsigned long last = millis();

  while (true) {
    unsigned long now = millis();
    float dt = (now - last) * 0.001f;

    if (dt < 0.033f) {
      delay(1);
      continue;
    }

    last = now;
    dt = constrain(dt, 0.001f, 0.08f);

    if (button_is_pressed(btn5)) return;

    if (gameOver) {
      display.fillScreen(BG);
      display.setTextSize(2);
      display.setTextColor(RED);
      display.setCursor(24, 12);
      display.print("GAME OVER");

      display.setTextSize(1);
      display.setTextColor(WHITE);
      display.setCursor(43, 39);
      display.print("SCORE ");
      display.print(score);

      display.setTextColor(CYAN);
      display.setCursor(24, 62);
      display.print("BTN7 TO RESTART");
      display.display();

      if (button_is_pressed(btn7)) {
        playerX = 0;
        speed = 0;
        distance = 0;
        damage = 0;
        score = 0;
        roadOffset = 0;
        gameOver = false;

        for (int i = 0; i < 5; i++) {
          carsX[i] = random(-1, 2) * 0.65f;
          carsZ[i] = 100 + i * 90;
        }
      }

      continue;
    }

    bool left = button_is_pressed(btn1);
    bool right = button_is_pressed(btn3);
    bool accelerate = button_is_pressed(btn4);
    bool brake = button_is_pressed(btn8);

    if (accelerate) speed += 55.0f * dt;
    else speed -= 12.0f * dt;

    if (brake) speed -= 90.0f * dt;

    speed = constrain(speed, 0.0f, 180.0f);

    float steering = (right ? 1.0f : 0.0f) -
                     (left ? 1.0f : 0.0f);

    playerX += steering * (0.9f + speed * 0.008f) * dt;

    curve = sinf(distance * 0.0015f) * 0.5f;
    roadOffset += curve * speed * dt * 0.004f;

    playerX -= curve * speed * dt * 0.002f;
    playerX = constrain(playerX, -1.8f, 1.8f);

    if (fabsf(playerX) > 1.0f) {
      speed -= 45.0f * dt;
      speed = max(0.0f, speed);
    }

    distance += speed * dt;
    score = (int)(distance * 0.1f);

    display.fillScreen(BG);

    display.fillRect(0, 20, 160, 60, GRASS);

    for (int y = 20; y < 80; y++) {
      float depth = (y - 20.0f) / 60.0f;
      float width = 5.0f + depth * depth * 78.0f;

      float bend = sinf(distance * 0.0015f +
                        (1.0f - depth) * 1.8f) *
                   (1.0f - depth) * 28.0f;

      float center = 80 + bend - roadOffset * depth * 10.0f;

      int l = center - width;
      int r = center + width;

      display.drawFastHLine(
        constrain(l, 0, 159),
        y,
        constrain(r - l, 0, 160),
        ROAD
      );

      if (((int)(distance * 0.12f + 1.0f / (depth + 0.05f)) % 18) < 9) {
        int stripe = max(1, (int)(depth * 3));

        display.fillRect(
          center - width * 0.33f - stripe / 2,
          y,
          stripe,
          1,
          WHITE
        );

        display.fillRect(
          center + width * 0.33f - stripe / 2,
          y,
          stripe,
          1,
          WHITE
        );
      }

      if (((int)(distance * 0.2f + y * 0.4f) % 16) < 8) {
        display.drawPixel(l, y, RED);
        display.drawPixel(r, y, RED);
      } else {
        display.drawPixel(l, y, WHITE);
        display.drawPixel(r, y, WHITE);
      }
    }

    for (int i = 0; i < 5; i++) {
      carsZ[i] -= speed * dt;

      if (carsZ[i] < 0) {
        carsZ[i] = 300 + random(0, 250);
        carsX[i] = random(-1, 2) * 0.65f;
      }

      float depth = 1.0f - carsZ[i] / 500.0f;

      if (depth <= 0 || depth >= 1) continue;

      float scale = depth * depth;
      float bend = sinf(distance * 0.0015f +
                        (1.0f - depth) * 1.8f) *
                   (1.0f - depth) * 28.0f;

      int cx = 80 + bend +
               carsX[i] * (5 + scale * 65) -
               roadOffset * depth * 10;

      int cy = 20 + depth * 60;
      int w = max(2, (int)(scale * 15));
      int h = max(3, (int)(scale * 19));

      uint16_t carColor = i % 2 ? YELLOW : BLUE;

      display.fillRoundRect(cx - w / 2, cy - h, w, h, 2, carColor);
      display.fillRect(
        cx - w / 3,
        cy - h + 2,
        max(1, w * 2 / 3),
        max(1, h / 3),
        BG
      );

      display.drawPixel(cx - w / 2, cy - 2, RED);
      display.drawPixel(cx + w / 2, cy - 2, RED);

      if (carsZ[i] < 15 &&
          fabsf(playerX - carsX[i]) < 0.28f) {
        damage += 35;
        speed *= 0.35f;
        carsZ[i] = 500;

        if (damage >= 100) gameOver = true;
      }
    }

    int px = 80 + playerX * 37;
    int py = 68;

    display.fillRoundRect(px - 10, py - 14, 20, 22, 4, CYAN);
    display.fillRoundRect(px - 7, py - 11, 14, 9, 2, BG);
    display.fillRect(px - 12, py - 5, 4, 10, BG);
    display.fillRect(px + 8, py - 5, 4, 10, BG);
    display.fillRect(px - 8, py + 3, 5, 3, RED);
    display.fillRect(px + 3, py + 3, 5, 3, RED);

    display.fillRoundRect(2, 2, 52, 16, 3, BG);
    display.setTextSize(1);
    display.setTextColor(CYAN);
    display.setCursor(5, 5);
    display.print((int)speed);
    display.print(" KMH");

    display.fillRoundRect(105, 2, 53, 16, 3, BG);
    display.setTextColor(WHITE);
    display.setCursor(109, 5);
    display.print(score);

    display.fillRect(58, 5, 42, 6, BG);
    display.fillRect(59, 6, 40, 4, RED);
    display.fillRect(59, 6, 40 * (100 - damage) / 100, 4, CYAN);

    display.display();
  }
}

void geometryDash(void) {
  const uint16_t BG = display.color565(7, 10, 24);
  const uint16_t BG2 = display.color565(13, 20, 43);
  const uint16_t PANEL = display.color565(16, 24, 47);
  const uint16_t CYAN = display.color565(45, 230, 255);
  const uint16_t BLUE = display.color565(55, 100, 255);
  const uint16_t PURPLE = display.color565(175, 65, 255);
  const uint16_t PINK = display.color565(255, 65, 155);
  const uint16_t WHITE = display.color565(240, 247, 255);
  const uint16_t MUTED = display.color565(100, 125, 160);
  const uint16_t YELLOW = display.color565(255, 205, 65);
  const uint16_t RED = display.color565(255, 65, 95);

  const int groundY = 64;
  const int playerX = 29;
  const int playerSize = 10;

  float playerY = groundY - playerSize;
  float velocityY = 0;
  float rotation = 0;
  float speed = 65;
  float distance = 0;
  float nextSpawn = 100;
  float jumpBuffer = 0;
  float coyoteTime = 0;
  float deathFlash = 0;

  bool grounded = true;
  bool dead = false;
  bool previousJump = false;

  int bestScore = 0;
  int score = 0;
  int attempts = 1;

  float obstacleX[12];
  int obstacleType[12];
  bool obstacleActive[12];

  float particleX[24];
  float particleY[24];
  float particleVX[24];
  float particleVY[24];
  float particleLife[24];
  uint16_t particleColor[24];

  for (int i = 0; i < 12; i++) {
    obstacleActive[i] = false;
    obstacleX[i] = 0;
    obstacleType[i] = 0;
  }

  for (int i = 0; i < 24; i++) {
    particleLife[i] = 0;
  }

  unsigned long lastFrame = millis();
  unsigned long deathTime = 0;

  while (true) {
    unsigned long now = millis();
    float dt = (now - lastFrame) * 0.001f;

    if (dt < 0.025f) {
      delay(1);
      continue;
    }

    lastFrame = now;
    dt = constrain(dt, 0.001f, 0.06f);

    if (button_is_pressed(btn5)) return;

    bool jump = button_is_pressed(btn2);
    bool fastFall = button_is_pressed(btn6);
    bool restart = button_is_pressed(btn7);

    if (dead && restart && now - deathTime > 350) {
      playerY = groundY - playerSize;
      velocityY = 0;
      rotation = 0;
      speed = 65;
      distance = 0;
      nextSpawn = 100;
      jumpBuffer = 0;
      coyoteTime = 0;
      deathFlash = 0;
      grounded = true;
      dead = false;
      previousJump = jump;
      score = 0;
      attempts++;

      for (int i = 0; i < 12; i++) {
        obstacleActive[i] = false;
      }

      for (int i = 0; i < 24; i++) {
        particleLife[i] = 0;
      }

      continue;
    }

    if (!dead) {
      speed = min(135.0f, 65.0f + distance * 0.012f);
      distance += speed * dt;
      score = (int)(distance / 10.0f);

      if (score > bestScore) bestScore = score;

      if (jump && !previousJump) {
        jumpBuffer = 0.12f;
      }

      previousJump = jump;

      jumpBuffer = max(0.0f, jumpBuffer - dt);

      if (grounded) {
        coyoteTime = 0.08f;
      } else {
        coyoteTime = max(0.0f, coyoteTime - dt);
      }

      if (jumpBuffer > 0 && coyoteTime > 0) {
        velocityY = -145.0f;
        grounded = false;
        jumpBuffer = 0;
        coyoteTime = 0;

        for (int i = 0; i < 24; i++) {
          if (particleLife[i] <= 0) {
            particleX[i] = playerX + playerSize / 2;
            particleY[i] = groundY;
            particleVX[i] = random(-50, 51);
            particleVY[i] = random(-35, 5);
            particleLife[i] = 0.25f;
            particleColor[i] = CYAN;
            break;
          }
        }
      }

      if (!grounded) {
        float gravity = 370.0f;

        if (jump && velocityY < 0) {
          gravity = 245.0f;
        }

        if (fastFall) {
          gravity = 750.0f;
        }

        velocityY += gravity * dt;
        velocityY = min(velocityY, 250.0f);

        playerY += velocityY * dt;

        rotation += 7.5f * dt;

        if (playerY >= groundY - playerSize) {
          playerY = groundY - playerSize;
          velocityY = 0;
          grounded = true;

          float quarter = 1.57079632679f;
          rotation = roundf(rotation / quarter) * quarter;

          for (int i = 0; i < 4; i++) {
            int p = -1;

            for (int j = 0; j < 24; j++) {
              if (particleLife[j] <= 0) {
                p = j;
                break;
              }
            }

            if (p >= 0) {
              particleX[p] = playerX + random(0, playerSize);
              particleY[p] = groundY;
              particleVX[p] = random(-50, 25);
              particleVY[p] = random(-45, -10);
              particleLife[p] = 0.2f;
              particleColor[p] = BLUE;
            }
          }
        }
      }

      nextSpawn -= speed * dt;

      if (nextSpawn <= 0) {
        for (int i = 0; i < 12; i++) {
          if (!obstacleActive[i]) {
            obstacleActive[i] = true;
            obstacleX[i] = 165;

            int difficulty = min(4, (int)(distance / 500));

            int choice = random(0, 100);

            if (choice < 55) {
              obstacleType[i] = 0;
            } else if (choice < 80) {
              obstacleType[i] = 1;
            } else if (choice < 94 && difficulty >= 1) {
              obstacleType[i] = 2;
            } else {
              obstacleType[i] = 0;
            }

            float gap = random(85, 125);

            if (obstacleType[i] == 1) {
              gap += 12;
            }

            if (obstacleType[i] == 2) {
              gap += 25;
            }

            nextSpawn = gap;
            break;
          }
        }
      }

      for (int i = 0; i < 12; i++) {
        if (!obstacleActive[i]) continue;

        obstacleX[i] -= speed * dt;

        int width = 10;
        int height = 11;

        if (obstacleType[i] == 1) {
          width = 15;
          height = 15;
        }

        if (obstacleType[i] == 2) {
          width = 22;
          height = 11;
        }

        if (obstacleX[i] < -30) {
          obstacleActive[i] = false;
          continue;
        }

        float px1 = playerX + 2;
        float px2 = playerX + playerSize - 2;
        float py1 = playerY + 2;
        float py2 = playerY + playerSize - 1;

        float ox1 = obstacleX[i] + 2;
        float ox2 = obstacleX[i] + width - 2;
        float oy1 = groundY - height + 3;
        float oy2 = groundY;

        if (px2 > ox1 &&
            px1 < ox2 &&
            py2 > oy1 &&
            py1 < oy2) {
          dead = true;
          deathTime = now;
          deathFlash = 1.0f;

          for (int p = 0; p < 24; p++) {
            particleX[p] = playerX + playerSize / 2;
            particleY[p] = playerY + playerSize / 2;

            float angle = random(0, 628) * 0.01f;
            float force = random(30, 125);

            particleVX[p] = cosf(angle) * force;
            particleVY[p] = sinf(angle) * force;

            particleLife[p] = random(35, 90) * 0.01f;

            particleColor[p] =
              p % 3 == 0 ? CYAN :
              p % 3 == 1 ? PURPLE : PINK;
          }

          break;
        }
      }

      if (grounded && random(0, 3) == 0) {
        for (int i = 0; i < 24; i++) {
          if (particleLife[i] <= 0) {
            particleX[i] = playerX + 2;
            particleY[i] = groundY - 2;
            particleVX[i] = -speed * 0.35f;
            particleVY[i] = random(-10, 5);
            particleLife[i] = 0.18f;
            particleColor[i] = PURPLE;
            break;
          }
        }
      }
    }

    for (int i = 0; i < 24; i++) {
      if (particleLife[i] <= 0) continue;

      particleX[i] += particleVX[i] * dt;
      particleY[i] += particleVY[i] * dt;
      particleVY[i] += 180.0f * dt;
      particleLife[i] -= dt;
    }

    deathFlash = max(0.0f, deathFlash - 3.0f * dt);

    display.fillScreen(BG);

    for (int y = 0; y < groundY; y += 8) {
      uint16_t color = y < 32 ? BG : BG2;
      display.drawFastHLine(0, y, 160, color);
    }

    float gridOffset = fmodf(distance * 0.2f, 20.0f);

    for (int x = -20; x < 180; x += 20) {
      int gx = x - (int)gridOffset;

      display.drawFastVLine(
        gx, 17, groundY - 17,
        display.color565(16, 28, 55)
      );
    }

    for (int y = 20; y < groundY; y += 12) {
      display.drawFastHLine(
        0, y, 160,
        display.color565(16, 28, 55)
      );
    }

    for (int i = 0; i < 9; i++) {
      float bx = i * 26.0f -
                 fmodf(distance * 0.08f, 26.0f);

      int h = 10 + (i * 13) % 20;

      display.fillRect(
        (int)bx,
        groundY - h,
        15,
        h,
        display.color565(13, 23, 47)
      );

      if (i % 2 == 0) {
        display.drawFastHLine(
          (int)bx,
          groundY - h,
          15,
          display.color565(25, 45, 82)
        );
      }
    }

    display.drawFastHLine(0, groundY, 160, CYAN);
    display.drawFastHLine(
      0, groundY + 1, 160,
      display.color565(18, 85, 115)
    );

    display.fillRect(
      0,
      groundY + 2,
      160,
      14,
      display.color565(12, 18, 37)
    );

    for (int i = 0; i < 12; i++) {
      int gx = i * 17 - (int)fmodf(distance * 0.7f, 17.0f);

      display.drawLine(
        gx, groundY + 3,
        gx - 8, 79,
        display.color565(27, 45, 75)
      );
    }

    for (int i = 0; i < 12; i++) {
      if (!obstacleActive[i]) continue;

      int ox = (int)obstacleX[i];

      if (obstacleType[i] == 0) {
        display.fillTriangle(
          ox, groundY,
          ox + 5, groundY - 11,
          ox + 10, groundY,
          PINK
        );

        display.drawLine(
          ox + 5, groundY - 9,
          ox + 8, groundY - 2,
          WHITE
        );
      }

      if (obstacleType[i] == 1) {
        display.fillRect(
          ox, groundY - 15,
          15, 15,
          PURPLE
        );

        display.drawRect(
          ox + 2, groundY - 13,
          11, 11,
          PINK
        );

        display.drawLine(
          ox + 4, groundY - 11,
          ox + 11, groundY - 4,
          WHITE
        );
      }

      if (obstacleType[i] == 2) {
        for (int s = 0; s < 2; s++) {
          int sx = ox + s * 11;

          display.fillTriangle(
            sx, groundY,
            sx + 5, groundY - 11,
            sx + 10, groundY,
            PINK
          );

          display.drawLine(
            sx + 5, groundY - 9,
            sx + 8, groundY - 2,
            WHITE
          );
        }
      }
    }

    for (int i = 0; i < 24; i++) {
      if (particleLife[i] <= 0) continue;

      int px = (int)particleX[i];
      int py = (int)particleY[i];

      if (px < 0 || px >= 160 || py < 0 || py >= 80) continue;

      int size = particleLife[i] > 0.3f ? 2 : 1;

      display.fillRect(
        px, py,
        size, size,
        particleColor[i]
      );
    }

    if (!dead) {
      float cx = playerX + playerSize * 0.5f;
      float cy = playerY + playerSize * 0.5f;

      float cr = cosf(rotation);
      float sr = sinf(rotation);

      float cornersX[4] = {-5, 5, 5, -5};
      float cornersY[4] = {-5, -5, 5, 5};

      int vx[4];
      int vy[4];

      for (int i = 0; i < 4; i++) {
        vx[i] = cx + cornersX[i] * cr - cornersY[i] * sr;
        vy[i] = cy + cornersX[i] * sr + cornersY[i] * cr;
      }

      display.fillTriangle(
        vx[0], vy[0],
        vx[1], vy[1],
        vx[2], vy[2],
        CYAN
      );

      display.fillTriangle(
        vx[0], vy[0],
        vx[2], vy[2],
        vx[3], vy[3],
        CYAN
      );

      for (int i = 0; i < 4; i++) {
        int j = (i + 1) % 4;

        display.drawLine(
          vx[i], vy[i],
          vx[j], vy[j],
          WHITE
        );
      }

      display.fillCircle(
        (int)cx,
        (int)cy,
        2,
        BG
      );
    }

    display.fillRoundRect(2, 2, 156, 13, 3, PANEL);

    display.setTextSize(1);
    display.setTextColor(CYAN);
    display.setCursor(5, 5);
    display.print("NEON DASH");

    display.setTextColor(WHITE);
    display.setCursor(105, 5);
    display.print(score);

    if (dead) {
      display.fillRoundRect(16, 19, 128, 40, 6, PANEL);
      display.drawRoundRect(16, 19, 128, 40, 6, PURPLE);

      display.setTextSize(2);
      display.setTextColor(PINK);
      display.setCursor(31, 23);
      display.print("CRASHED");

      display.setTextSize(1);
      display.setTextColor(WHITE);
      display.setCursor(27, 45);
      display.print("SCORE ");
      display.print(score);

      display.setTextColor(CYAN);
      display.setCursor(88, 45);
      display.print("BEST ");
      display.print(bestScore);

      display.setTextColor(WHITE);
      display.setCursor(32, 70);
      display.print("BTN7 RESTART");
    }

    if (deathFlash > 0.7f) {
      display.drawRect(0, 0, 160, 80, WHITE);
      display.drawRect(1, 1, 158, 78, PINK);
    }

    display.display();
  }
}

void flightSim() {
  const float PI2 = 6.28318530718f;
  const float DEG = 0.01745329252f;

  const uint16_t SKY_TOP = display.color565(65, 28, 12);
  const uint16_t SKY_LOW = display.color565(205, 145, 275);
  const uint16_t GROUND = display.color565(48, 85, 32);
  const uint16_t GROUND_DARK = display.color565(38, 65, 23);
  const uint16_t RUNWAY = display.color565(48, 52, 60);
  const uint16_t RUNWAY_EDGE = display.color565(220, 220, 205);
  const uint16_t WHITE = display.color565(245, 248, 255);
  const uint16_t CYAN = display.color565(55, 225, 255);
  const uint16_t GREEN = display.color565(145, 255, 80);
  const uint16_t AMBER = display.color565(255, 190, 60);
  const uint16_t RED = display.color565(75, 65, 255);
  const uint16_t PLANE = display.color565(215, 225, 240);
  const uint16_t PLANE_DARK = display.color565(65, 85, 115);

  float x = 0.0f;
  float y = 0.0f;
  float z = -350.0f;

  float speed = 0.0f;
  float verticalSpeed = 0.0f;
  float throttle = 0.0f;

  float pitch = 0.0f;
  float roll = 0.0f;
  float heading = 0.0f;

  const float runwayLength = 1500.0f;
  const float runwayWidth = 50.0f;

  bool grounded = true;
  bool crashed = false;

  unsigned long lastFrame = millis();
  unsigned long crashTime = 0;

  auto project = [&](float wx, float wy, float wz, int &sx, int &sy) -> bool {
    float dx = wx - x;
    float dy = wy - (y + 3.0f);
    float dz = wz - z;

    float sh = sinf(heading);
    float ch = cosf(heading);

    float rx = dx * ch - dz * sh;
    float rz = dx * sh + dz * ch;

    float cp = cosf(pitch * 0.45f);
    float sp = sinf(pitch * 0.45f);

    float ry = dy * cp - rz * sp;
    float depth = dy * sp + rz * cp;

    if (depth < 3.0f) return false;

    float perspective = 95.0f / depth;

    float px = rx * perspective;
    float py = ry * perspective;

    float cr = cosf(roll * 0.55f);
    float sr = sinf(roll * 0.55f);

    sx = 80 + (int)(px * cr + py * sr);
    sy = 39 - (int)(py * cr - px * sr);

    return true;
  };

  while (true) {
    unsigned long now = millis();
    float dt = (now - lastFrame) * 0.001f;

    if (dt < 0.033f) {
      delay(1);
      continue;
    }

    lastFrame = now;
    dt = constrain(dt, 0.001f, 0.08f);

    if (button_is_pressed(btn5)) return;

    bool left = button_is_pressed(btn1);
    bool right = button_is_pressed(btn3);
    bool up = button_is_pressed(btn2);
    bool down = button_is_pressed(btn6);
    bool throttleUp = button_is_pressed(btn4);
    bool throttleDown = button_is_pressed(btn8);
    bool airBrakes = button_is_pressed(btn7);

    if (throttleUp) throttle += 0.45f * dt;
    if (throttleDown) throttle -= 0.45f * dt;

    throttle = constrain(throttle, 0.0f, 1.0f);

    float rollInput = (left ? 1.0f : 0.0f) - (right ? 1.0f : 0.0f);
    float pitchInput = (up ? 1.0f : 0.0f) - (down ? 1.0f : 0.0f);

    float targetRoll = rollInput * 0.85f;
    float rollResponse = grounded ? 1.8f : 2.5f;

    roll += (targetRoll - roll) * constrain(rollResponse * dt, 0.0f, 1.0f);

    if (grounded) {
      roll *= 0.94f;
      pitch += pitchInput * 0.55f * dt;
      pitch = constrain(pitch, -0.08f, 0.24f);
    } else {
      pitch += pitchInput * 0.65f * dt;
      pitch = constrain(pitch, -0.65f, 0.65f);

      if (!up && !down) {
        pitch *= 1.0f - 0.12f * dt;
      }
    }

    bool onRunway =
      fabsf(x) < runwayWidth * 0.5f &&
      z > -runwayLength * 0.5f &&
      z < runwayLength * 0.5f;

    float airDensity = expf(-y / 9000.0f);
    float thrust = throttle * 19.0f;

    float drag = (0.0028f + 0.0015f * fabsf(pitch)) * speed * speed;
    drag *= airDensity;

    if (airBrakes) {
      drag += 0.006f * speed * speed * airDensity;
    }

    float acceleration = thrust - drag;

    if (grounded) {
      acceleration -= onRunway ? 1.2f : 5.5f;

      if (airBrakes) {
        acceleration -= 3.0f;
      }
    }

    speed += acceleration * dt;
    speed = constrain(speed, 0.0f, 120.0f);

    float stallSpeed = 21.0f;
    float liftFactor = constrain(
      (speed - 12.0f) / (stallSpeed - 12.0f),
      0.0f,
      1.0f
    );

    float lift = 0.0f;

    if (!grounded) {
      float angleOfAttack = pitch - atan2f(verticalSpeed, max(speed, 1.0f));

      float cl = 0.35f + 4.0f * angleOfAttack;
      cl = constrain(cl, -0.5f, 1.45f);

      if (angleOfAttack > 0.30f) {
        cl *= constrain(
          1.0f - (angleOfAttack - 0.30f) * 2.8f,
          0.15f,
          1.0f
        );
      }

      lift = 0.0105f * speed * speed * cl * airDensity;
      lift *= cosf(roll);

      float verticalAcceleration = lift - 9.81f;

      verticalSpeed += verticalAcceleration * dt;

      float desiredVerticalSpeed = speed * sinf(pitch);

      verticalSpeed +=
        (desiredVerticalSpeed - verticalSpeed) *
        constrain(0.22f * liftFactor * dt, 0.0f, 1.0f);

      verticalSpeed = constrain(verticalSpeed, -55.0f, 35.0f);

      y += verticalSpeed * dt;

      float turnRate = -(9.81f * tanf(roll) / max(speed, 15.0f));
      heading += turnRate * dt;

      if (speed < stallSpeed) {
        pitch -= 0.12f * dt;
      }
    } else {
      y = 0;
      verticalSpeed = 0;

      if (speed > 22.0f && pitch > 0.07f) {
        grounded = false;
        verticalSpeed = 1.5f;
        y = 0.1f;
      }

      heading += rollInput * 0.15f * dt *
                 constrain(speed / 30.0f, 0.0f, 1.0f);
    }

    x += sinf(heading) * speed * dt;
    z += cosf(heading) * speed * dt;

    if (y <= 0.0f && !grounded) {
      onRunway =
        fabsf(x) < runwayWidth * 0.5f &&
        z > -runwayLength * 0.5f &&
        z < runwayLength * 0.5f;

      bool safeLanding =
        verticalSpeed > (onRunway ? -5.0f : -3.5f) &&
        fabsf(roll) < (onRunway ? 0.30f : 0.22f) &&
        fabsf(pitch) < 0.22f &&
        speed < (onRunway ? 45.0f : 30.0f);

      grounded = true;
      y = 0;
      verticalSpeed = 0;
      pitch = 0;
      roll = 0;

      if (!safeLanding) {
        speed *= 0.65f;
      }
    }

    if (heading > PI2) heading -= PI2;
    if (heading < -PI2) heading += PI2;

    display.fillScreen(SKY_TOP);

    float horizon = 39.0f + pitch * 42.0f;

    int horizonLeft = horizon - sinf(roll) * 85.0f;
    int horizonRight = horizon + sinf(roll) * 85.0f;

    for (int py = 0; py < 80; py++) {
      float t = py / 79.0f;

      uint16_t skyColor = display.color565(
        65 + (int)(63 * t),
        28 + (int)(117 * t),
        12 + (int)(140 * t)
      );

      if (horizonLeft < py && horizonRight < py) {
        display.drawFastHLine(0, py, 160, GROUND);
      } else if (horizonLeft > py && horizonRight > py) {
        display.drawFastHLine(0, py, 160, skyColor);
      } else {
        for (int px = 0; px < 160; px++) {
          float h = horizonLeft +
                    (horizonRight - horizonLeft) * px / 159.0f;

          display.drawPixel(
            px, py,
            py >= h ? GROUND : skyColor
          );
        }
      }
    }

    int ax, ay, bx, by, cx, cy, dx, dy;

    float runwayNear = -runwayLength * 0.5f;
    float runwayFar = runwayLength * 0.5f;
    float halfWidth = runwayWidth * 0.5f;

    bool a = project(-halfWidth, 0.05f, runwayNear, ax, ay);
    bool b = project(halfWidth, 0.05f, runwayNear, bx, by);
    bool c = project(halfWidth, 0.05f, runwayFar, cx, cy);
    bool d = project(-halfWidth, 0.05f, runwayFar, dx, dy);

    if (a && b && c && d) {
      display.fillTriangle(ax, ay, bx, by, cx, cy, RUNWAY);
      display.fillTriangle(ax, ay, cx, cy, dx, dy, RUNWAY);

      display.drawLine(ax, ay, dx, dy, RUNWAY_EDGE);
      display.drawLine(bx, by, cx, cy, RUNWAY_EDGE);
    }

    for (int i = -5; i < 5; i++) {
      float mz = i * 100.0f;

      int x1, y1, x2, y2;
      int x3, y3, x4, y4;

      bool p1 = project(-1.2f, 0.1f, mz, x1, y1);
      bool p2 = project(1.2f, 0.1f, mz, x2, y2);
      bool p3 = project(-1.2f, 0.1f, mz + 45, x3, y3);
      bool p4 = project(1.2f, 0.1f, mz + 45, x4, y4);

      if (p1 && p2 && p3 && p4) {
        display.fillTriangle(x1, y1, x2, y2, x3, y3, WHITE);
        display.fillTriangle(x2, y2, x3, y3, x4, y4, WHITE);
      }
    }

    for (int i = -5; i <= 5; i++) {
      float rz = i * 100.0f;

      for (int side = -1; side <= 1; side += 2) {
        int lx, ly;

        if (project(
          side * (halfWidth + 2.0f),
          0.2f,
          rz,
          lx, ly
        )) {
          if (lx >= 0 && lx < 160 && ly >= 0 && ly < 80) {
            display.fillCircle(lx, ly, 1, AMBER);
          }
        }
      }
    }

    float wingTilt = -(sinf(roll) * 13.0f);
    float noseOffset = pitch * 10.0f;

    int planeX = 80;
    int planeY = 57;

    display.fillTriangle(
      planeX - 27,
      planeY + (int)wingTilt,
      planeX - 5,
      planeY - 3,
      planeX - 5,
      planeY + 4,
      PLANE_DARK
    );

    display.fillTriangle(
      planeX + 27,
      planeY - (int)wingTilt,
      planeX + 5,
      planeY - 3,
      planeX + 5,
      planeY + 4,
      PLANE_DARK
    );

    display.fillTriangle(
      planeX - 29,
      planeY + (int)wingTilt - 2,
      planeX - 4,
      planeY - 5,
      planeX - 3,
      planeY,
      PLANE
    );

    display.fillTriangle(
      planeX + 29,
      planeY - (int)wingTilt - 2,
      planeX + 4,
      planeY - 5,
      planeX + 3,
      planeY,
      PLANE
    );

    display.fillTriangle(
      planeX,
      planeY - 17 - (int)noseOffset,
      planeX - 5,
      planeY + 12,
      planeX + 5,
      planeY + 12,
      PLANE
    );

    display.fillTriangle(
      planeX,
      planeY + 2,
      planeX - 13,
      planeY + 15 + (int)(wingTilt * 0.35f),
      planeX + 13,
      planeY + 15 - (int)(wingTilt * 0.35f),
      PLANE_DARK
    );

    display.fillTriangle(
      planeX,
      planeY + 5,
      planeX - 11,
      planeY + 13 + (int)(wingTilt * 0.35f),
      planeX + 11,
      planeY + 13 - (int)(wingTilt * 0.35f),
      PLANE
    );

    display.fillTriangle(
      planeX - 3,
      planeY - 7,
      planeX,
      planeY - 13 - (int)noseOffset,
      planeX + 3,
      planeY - 7,
      PLANE_DARK
    );

    display.drawLine(
      planeX - 29,
      planeY + (int)wingTilt - 2,
      planeX - 25,
      planeY + (int)wingTilt - 2,
      RED
    );

    display.drawLine(
      planeX + 25,
      planeY - (int)wingTilt - 2,
      planeX + 29,
      planeY - (int)wingTilt - 2,
      GREEN
    );

    display.fillRoundRect(
      2, 2, 52, 17, 3,
      display.color565(8, 18, 30)
    );

    display.setTextSize(1);
    display.setTextColor(CYAN);
    display.setCursor(5, 4);
    display.print("SPD");

    display.setTextColor(WHITE);
    display.setCursor(5, 12);
    display.print((int)(speed * 1.94384f));
    display.print(" KT");

    display.fillRoundRect(
      106, 2, 52, 17, 3,
      display.color565(8, 18, 30)
    );

    display.setTextColor(CYAN);
    display.setCursor(109, 4);
    display.print("ALT");

    display.setTextColor(WHITE);
    display.setCursor(109, 12);
    display.print((int)(y * 3.28084f));
    display.print(" FT");

    display.fillRoundRect(
      57, 2, 46, 12, 3,
      display.color565(8, 18, 30)
    );

    display.setCursor(61, 4);

    if (airBrakes) {
      display.setTextColor(AMBER);
      display.print("BRAKES");
    } else if (grounded) {
      display.setTextColor(GREEN);
      display.print("GROUND");
    } else if (speed < stallSpeed) {
      display.setTextColor(RED);
      display.print("STALL");
    } else {
      display.setTextColor(CYAN);
      display.print("FLIGHT");
    }

    display.fillRoundRect(
      2, 69, 156, 10, 3,
      display.color565(8, 18, 30)
    );

    display.setTextColor(WHITE);
    display.setCursor(5, 71);
    display.print("THR");

    display.drawRoundRect(29, 72, 48, 5, 2, PLANE_DARK);

    display.fillRoundRect(
      30, 73,
      (int)(46 * throttle),
      3, 1,
      throttle > 0.85f ? AMBER : GREEN
    );

    display.setCursor(84, 71);
    display.print((int)(throttle * 100));
    display.print("%");

    display.setTextColor(CYAN);
    display.setCursor(121, 71);

    int hdg = ((int)(heading / DEG) % 360 + 360) % 360;

    if (hdg < 100) display.print("0");
    if (hdg < 10) display.print("0");

    display.print(hdg);

    display.display();
  }
}
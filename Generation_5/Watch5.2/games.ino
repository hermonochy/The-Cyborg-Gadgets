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
  uint16_t INV1 = display.color565(0,200,200);
  uint16_t INV2 = display.color565(200,120,0);
  uint16_t INV3 = display.color565(200,0,120);
  uint16_t INV4 = display.color565(120,200,0);
  uint16_t BUL_COL = display.color565(255,255,255);
  uint16_t UFO_COL = display.color565(255,200,0);
  const int cols = 8;
  const int rows = 4;
  struct Inv { int x,y; bool alive; uint8_t frame; };
  Inv inv[rows][cols];
  int startX = 12;
  int startY = 0;
  int gapX = 12;
  int gapY = 10;
  for (int r=0;r<rows;r++) for (int c=0;c<cols;c++) { inv[r][c].x = startX + c*gapX; inv[r][c].y = startY + r*gapY; inv[r][c].alive = true; inv[r][c].frame = (r+c)%2; }
  int dir = 1;
  unsigned long lastStep = millis();
  int stepInterval = 600;
  const int playerW = 12;
  const int playerH = 4;
  int playerX = (SCREEN_WIDTH-playerW)/2;
  int playerY = SCREEN_HEIGHT - 12;
  const int maxPB = 3;
  struct PB{int x,y; bool a;};
  PB pbullets[maxPB];
  for (int i=0;i<maxPB;i++) pbullets[i].a=false;
  const int maxEB = 6;
  struct EB{int x,y; bool a;};
  EB ebullets[maxEB];
  for (int i=0;i<maxEB;i++) ebullets[i].a=false;
  int lives = 3;
  int score = 0;
  unsigned long lastShoot = 0;
  int shootCooldown = 300;
  unsigned long lastEnemyShoot = millis();
  int enemyShootInterval = 800;
  bool ufoActive = false;
  int ufoX = -30;
  int ufoY = 6;
  unsigned long lastUfo = millis();
  int ufoInterval = 12000;
  unsigned long frameToggle = millis();
  while (true) {
    if (button_is_pressed(btn1, false) && playerX > 2) playerX -= 3;
    if (button_is_pressed(btn4, false) && playerX < SCREEN_WIDTH-playerW-2) playerX += 3;
    if (button_is_pressed(btn5, false) && millis() - lastShoot > shootCooldown) {
      for (int i=0;i<maxPB;i++) if (!pbullets[i].a) { pbullets[i].a=true; pbullets[i].x = playerX + playerW/2; pbullets[i].y = playerY; lastShoot = millis(); break; }
    }
    if (button_is_pressed(btn8)) return;
    unsigned long now = millis();
    if (now - lastStep > stepInterval) {
      bool hitEdge = false;
      for (int r=0;r<rows;r++) for (int c=0;c<cols;c++) if (inv[r][c].alive) {
        int nx = inv[r][c].x + dir*6;
        if (nx < 2 || nx > SCREEN_WIDTH-10) hitEdge = true;
      }
      if (hitEdge) {
        for (int r=0;r<rows;r++) for (int c=0;c<cols;c++) if (inv[r][c].alive) inv[r][c].y += 8;
        dir = -dir;
      } else {
        for (int r=0;r<rows;r++) for (int c=0;c<cols;c++) if (inv[r][c].alive) inv[r][c].x += dir*6;
      }
      lastStep = now;
      for (int r=0;r<rows;r++) for (int c=0;c<cols;c++) if (inv[r][c].alive) inv[r][c].frame ^= 1;
      int remaining = 0;
      for (int r=0;r<rows;r++) for (int c=0;c<cols;c++) if (inv[r][c].alive) remaining++;
      if (remaining==0) {
        for (int r=0;r<rows;r++) for (int c=0;c<cols;c++) { inv[r][c].alive = true; inv[r][c].x = startX + c*gapX; inv[r][c].y = startY + r*gapY; }
        dir = 1;
        stepInterval = max(120, stepInterval - 80);
      } else {
        stepInterval = max(120, 600 - ( (16-remaining) * 30 ));
      }
    }
    if (now - lastEnemyShoot > enemyShootInterval) {
      int shooterCol = random(0, cols);
      int shooterRow = -1;
      for (int r=rows-1;r>=0;r--) if (inv[r][shooterCol].alive) { shooterRow = r; break;}
      if (shooterRow>=0) {
        for (int i=0;i<maxEB;i++) if (!ebullets[i].a) { ebullets[i].a = true; ebullets[i].x = inv[shooterRow][shooterCol].x + 4; ebullets[i].y = inv[shooterRow][shooterCol].y + 6; break; }
      }
      lastEnemyShoot = now;
      enemyShootInterval = max(300, 800 - (score/10));
    }
    if (!ufoActive && now - lastUfo > ufoInterval) { ufoActive = true; ufoX = -30; lastUfo = now; }
    if (ufoActive) { ufoX += 2; if (ufoX > SCREEN_WIDTH+10) { ufoActive = false; ufoX = -30; lastUfo = now; } }
    for (int i=0;i<maxPB;i++) if (pbullets[i].a) {
      pbullets[i].y -= 6;
      if (pbullets[i].y < 0) pbullets[i].a = false;
    }
    for (int i=0;i<maxEB;i++) if (ebullets[i].a) {
      ebullets[i].y += 4;
      if (ebullets[i].y > SCREEN_HEIGHT) ebullets[i].a = false;
    }
    for (int i=0;i<maxPB;i++) if (pbullets[i].a) {
      for (int r=0;r<rows;r++) for (int c=0;c<cols;c++) if (inv[r][c].alive) {
        if (pbullets[i].x >= inv[r][c].x-1 && pbullets[i].x <= inv[r][c].x+9 && pbullets[i].y >= inv[r][c].y-1 && pbullets[i].y <= inv[r][c].y+6) {
          inv[r][c].alive = false;
          pbullets[i].a = false;
          score += 10 + (rows - r)*5;
        }
      }
      if (ufoActive && pbullets[i].a) {
        if (pbullets[i].x >= ufoX && pbullets[i].x <= ufoX+20 && pbullets[i].y >= ufoY && pbullets[i].y <= ufoY+8) {
          score += random(50,201);
          pbullets[i].a = false;
          ufoActive = false;
          ufoX = -30;
          lastUfo = now;
        }
      }
    }
    for (int i=0;i<maxEB;i++) if (ebullets[i].a) {
      if (ebullets[i].x >= playerX && ebullets[i].x <= playerX+playerW && ebullets[i].y >= playerY && ebullets[i].y <= playerY+playerH) {
        ebullets[i].a = false;
        lives--;
        if (lives<=0) {
          display.fillScreen(colourBG);
          display.setTextSize(2);
          display.setCursor(18,18);
          display.print("GAME OVER");
          display.setTextSize(1);
          display.setCursor(34,44);
          display.print("Score:");
          display.print(score);
          display.display();
          while(!a_button_is_pressed()) delay(50);
          return;
        }
      }
    }
    for (int r=0;r<rows;r++) for (int c=0;c<cols;c++) if (inv[r][c].alive) {
      if (inv[r][c].y + 6 >= playerY) {
        display.fillScreen(colourBG);
        display.setTextSize(2);
        display.setCursor(8,18);
        display.print("INVADERS WIN");
        display.setTextSize(1);
        display.setCursor(28,44);
        display.print("Score:");
        display.print(score);
        display.display();
        while(!a_button_is_pressed()) delay(50);
        return;
      }
    }
    display.fillScreen(colourBG);
    for (int r=0;r<rows;r++) for (int c=0;c<cols;c++) if (inv[r][c].alive) {
      uint16_t col = (r==0?INV1:(r==1?INV2:(r==2?INV3:INV4)));
      if (inv[r][c].frame) display.fillRect(inv[r][c].x, inv[r][c].y, 8, 6, col);
      else { display.fillRect(inv[r][c].x+1, inv[r][c].y, 6, 6, col); display.drawPixel(inv[r][c].x+4, inv[r][c].y-1, col); }
    }
    if (ufoActive) display.fillRect(ufoX, ufoY, 20, 8, UFO_COL);
    for (int i=0;i<maxPB;i++) if (pbullets[i].a) display.fillRect(pbullets[i].x, pbullets[i].y, 2, 4, BUL_COL);
    for (int i=0;i<maxEB;i++) if (ebullets[i].a) display.fillRect(ebullets[i].x, ebullets[i].y, 2, 4, INV2);
    display.fillRect(playerX, playerY, playerW, playerH, RED);
    display.fillRect(playerX+4, playerY-3, 4, 3, YELLOW);
    display.setTextSize(1);
    display.setCursor(2,1);
    display.print("S:");
    display.print(score);
    display.setCursor(70,1);
    display.print("L:");
    display.print(lives);
    display.display();
    delay(25);
  }
}

void snake(void) {
  struct SnakeSegment { int x; int y; };
  SnakeSegment snake[50];
  int snakeLength = 3;
  
  snake[0].x = 60; snake[0].y = 30;
  snake[1].x = 56; snake[1].y = 30;
  snake[2].x = 52; snake[2].y = 30;
  
  int dirX = 4, dirY = 0;
  int nextDirX = 4, nextDirY = 0;
  
  int foodX = random(10, 120);
  int foodY = random(10, 55);
  
  int score = 0;
  bool gameOver = false;
  unsigned long lastMove = 0;
  
  while (!gameOver) {
    unsigned long now = millis();
    
    if (button_is_pressed(btn1, false) && dirX == 0) { nextDirX = -4; nextDirY = 0; }
    if (button_is_pressed(btn3, false) && dirX == 0) { nextDirX = 4; nextDirY = 0; }
    if (button_is_pressed(btn2, false) && dirY == 0) { nextDirX = 0; nextDirY = -4; }
    if (button_is_pressed(btn6, false) && dirY == 0) { nextDirX = 0; nextDirY = 4; }
    if (button_is_pressed(btn8)) return;
    
    if (now - lastMove > 150) {
      dirX = nextDirX;
      dirY = nextDirY;
      
      for (int i = snakeLength - 1; i > 0; i--) {
        snake[i].x = snake[i - 1].x;
        snake[i].y = snake[i - 1].y;
      }
      
      snake[0].x += dirX;
      snake[0].y += dirY;
      
      lastMove = now;
      
      if (snake[0].x < 0) snake[0].x = SCREEN_WIDTH;
      if (snake[0].x > SCREEN_WIDTH) snake[0].x = 0;
      if (snake[0].y < 0) snake[0].y = SCREEN_HEIGHT;
      if (snake[0].y > SCREEN_HEIGHT) snake[0].y = 0;
      
      for (int i = 1; i < snakeLength; i++) {
        if (snake[0].x == snake[i].x && snake[0].y == snake[i].y) {
          gameOver = true;
        }
      }
      
      if (snake[0].x >= foodX - 2 && snake[0].x <= foodX + 2 &&
          snake[0].y >= foodY - 2 && snake[0].y <= foodY + 2) {
        snakeLength++;
        score += 10;
        foodX = random(10, 120);
        foodY = random(10, 55);
      }
    }
    
    display.fillScreen(colourBG);
    
    for (int i = 0; i < snakeLength; i++) {
      display.fillRect(snake[i].x, snake[i].y, 3, 3, YELLOW);
    }
    
    display.fillRect(foodX, foodY, 3, 3, RED);
    
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.print("Len:");
    display.print(snakeLength);
    display.setCursor(65, 0);
    display.print("Score:");
    display.print(score);
    
    display.display();
    delay(30);
  }
  
  display.fillScreen(colourBG);
  display.setTextSize(2);
  display.setCursor(20, 20);
  display.print("Game Over");
  display.setTextSize(1);
  display.setCursor(15, 45);
  display.print("Score: ");
  display.print(score);
  display.display();
  while(!a_button_is_pressed()){}
}

void carRacer() {
  int w = display.width();
  int h = display.height();

  uint16_t COL_ROAD = display.color565(40, 40, 40);
  uint16_t COL_BG = display.color565(6, 18, 30);
  uint16_t COL_LINE = display.color565(250, 250, 200);
  uint16_t COL_GRASS = display.color565(10, 90, 30);
  uint16_t COL_PLAYER = display.color565(220, 40, 40);
  uint16_t COL_ENEMY = display.color565(40, 160, 220);
  uint16_t COL_SHIELD = display.color565(120, 200, 255);
  uint16_t COL_PART = display.color565(255, 200, 60);

  auto clampf = [&](float v, float a, float b)->float { if (v < a) return a; if (v > b) return b; return v; };

  // monochrome 16x16 car bitmap (rows: 16, each row 2 bytes MSB first)
  const uint8_t playerCarBmp[32] = {
    0x00,0x00,
    0x06,0x00,
    0x0F,0x00,
    0x1F,0x80,
    0x3F,0xC0,
    0x7F,0xE0,
    0xFF,0xF0,
    0xFF,0xF0,
    0xFF,0xF0,
    0x7F,0xE0,
    0x3F,0xC0,
    0x1F,0x80,
    0x0E,0x00,
    0x0E,0x00,
    0x00,0x00,
    0x00,0x00
  };

  const uint8_t enemyCarBmp[32] = {
    0x00,0x00,
    0x18,0x00,
    0x3C,0x00,
    0x7E,0x00,
    0xFF,0x00,
    0xFF,0x80,
    0xFF,0xC0,
    0xFF,0xC0,
    0xFF,0xC0,
    0xFF,0x80,
    0x7E,0x00,
    0x3C,0x00,
    0x18,0x00,
    0x18,0x00,
    0x00,0x00,
    0x00,0x00
  };

  auto drawBitmap16 = [&](int sx, int sy, const uint8_t *bmp, uint16_t col) {
    for (int r = 0; r < 16; ++r) {
      uint16_t mask = (bmp[r*2] << 8) | bmp[r*2+1];
      for (int b = 0; b < 16; ++b) {
        if (mask & (1 << (15 - b))) display.drawPixel(sx + b, sy + r, col);
      }
    }
  };

  const int LANES = 3;
  int laneX[LANES];
  int laneCenter = w / 2;
  int laneSpacing = min(28, w/8);
  for (int i = 0; i < LANES; ++i) laneX[i] = laneCenter + (i - (LANES/2)) * laneSpacing - 8;

  int playerLane = LANES/2;
  int playerY = h - 28;
  int playerW = 16, playerH = 16;
  int playerX = laneX[playerLane];

  float speed = 0.0f; // player speed 0..1 (affects scroll)
  const float MAX_SPEED = 1.6f;
  const float acc = 0.8f;
  const float dec = 1.2f;

  struct Ob { bool active; int lane; float y; int type; float speed; bool isPower; };
  const int MAX_OBS = 12;
  Ob obs[MAX_OBS];
  for (int i=0;i<MAX_OBS;i++) obs[i].active = false;

  struct Part { int x,y; int life; uint16_t col; };
  const int MAX_PART = 40;
  Part parts[MAX_PART]; for (int i=0;i<MAX_PART;i++) parts[i].life = 0;

  int score = 0;
  int coins = 0;
  int lives = 3;
  bool shield = false;
  unsigned long shieldTill = 0;
  unsigned long lastSpawn = millis();
  unsigned long lastTime = millis();
  int baseScroll = 60; // pixels per second at speed=1
  int spawnInterval = 900; // ms
  int difficulty = 0;
  int combo = 0;
  unsigned long comboTimer = 0;

  randomSeed((unsigned long)millis());

  auto emitPart = [&](int x, int y, uint16_t c, int life){
    for (int i=0;i<MAX_PART;i++) if (parts[i].life==0) { parts[i].x = x + random(-4,5); parts[i].y = y + random(-4,5); parts[i].col = c; parts[i].life = life; break; }
  };

  while (true) {
    unsigned long now = millis();
    unsigned long dt_ms = now - lastTime;
    if (dt_ms < 20) { delay(20 - dt_ms); now = millis(); dt_ms = now - lastTime; }
    float dt = dt_ms / 1000.0f;
    lastTime = now;

    if (button_is_pressed(btn5, true)) return;

    bool left = button_is_pressed(btn1);
    bool right = button_is_pressed(btn3);
    bool accel = button_is_pressed(btn2);
    bool brake = button_is_pressed(btn6);
    bool usePower = button_is_pressed(btn4, true);
    bool dropPower = button_is_pressed(btn8, true);

    if (left && !right) {
      playerLane = max(0, playerLane - 1);
      playerX = laneX[playerLane];
      delay(120);
    } else if (right && !left) {
      playerLane = min(LANES-1, playerLane + 1);
      playerX = laneX[playerLane];
      delay(120);
    }

    if (accel) speed += acc * dt;
    if (brake) speed -= dec * dt;
    speed = clampf(speed, 0.0f, MAX_SPEED);

    // use power: if on powerup (shield) activate shield; if coin collect later
    if (usePower) {
      if (!shield && coins >= 5) { shield = true; shieldTill = now + 6000; coins -= 5; }
    }
    if (dropPower) {
      // instant nitro: small speed burst consuming coins if available
      if (coins >= 3) { speed = min(MAX_SPEED*1.1f, speed + 0.9f); coins -= 3; }
    }

    if (shield && (int)(now - shieldTill) > 0) shield = false;

    // spawn obstacles/powerups
    if (now - lastSpawn > (unsigned long)max(300, spawnInterval - difficulty*40)) {
      lastSpawn = now;
      for (int i=0;i<MAX_OBS;i++) if (!obs[i].active) {
        obs[i].active = true;
        obs[i].lane = random(0, LANES);
        obs[i].y = -random(16,60);
        int r = random(0,100);
        if (r < 10) { obs[i].type = 2; obs[i].isPower = true; } // shield powerup
        else if (r < 28) { obs[i].type = 1; obs[i].isPower = true; } // coin
        else { obs[i].type = 0; obs[i].isPower = false; } // obstacle car
        obs[i].speed = 0.6f + random(0,60)/100.0f + difficulty*0.02f;
        break;
      }
      difficulty = min(12, difficulty + 1);
    }

    // scroll obstacles downward relative to player's speed
    float scroll = (baseScroll * (0.6f + speed)) * dt;
    for (int i=0;i<MAX_OBS;i++) if (obs[i].active) {
      obs[i].y += obs[i].speed * scroll;
      // collision
      int ox = laneX[obs[i].lane];
      int oy = (int)obs[i].y;
      if (oy > h + 20) { obs[i].active = false; continue; }
      // if overlaps player's lane and y
      if (abs(oy - playerY) < 14 && obs[i].lane == playerLane && obs[i].y > playerY - 18) {
        if (obs[i].isPower) {
          // powerups picked
          if (obs[i].type == 1) { coins++; score += 10; combo++; comboTimer = now; emitPart(playerX+8, playerY+4, COL_PART, 18); }
          if (obs[i].type == 2) { shield = true; shieldTill = now + 7000; emitPart(playerX+8, playerY+4, COL_SHIELD, 26); }
          obs[i].active = false;
        } else {
          // obstacle collision
          if (shield) {
            shield = false;
            obs[i].active = false;
            emitPart(playerX+8, playerY+4, COL_SHIELD, 24);
            score += 25;
          } else {
            // crash sequence
            lives--;
            for (int p=0;p<14;p++) emitPart(playerX + random(-8,9), playerY + random(-8,9), display.color565(255,80,60), 18);
            speed *= 0.3f;
            obs[i].active = false;
            combo = 0;
            if (lives <= 0) {
              display.fillScreen(display.color565(30,6,6));
              display.setTextSize(2);
              display.setCursor((w/2)-36, (h/2)-10);
              display.print("CRASH!");
              display.setTextSize(1);
              display.setCursor((w/2)-36, (h/2)+14);
              display.print("SCORE:");
              display.print(score);
              display.display();
              while (!a_button_is_pressed()) delay(50);
              return;
            }
          }
        }
      }
    }

    // update particles
    for (int i=0;i<MAX_PART;i++) if (parts[i].life>0) {
      parts[i].life--;
      parts[i].y += 1;
    }

    // scoring for surviving
    score += (int)(speed * 8 * dt_ms / 20);
    if (combo > 0 && now - comboTimer > 2000) combo = 0;

    // draw scene
    display.fillScreen(COL_BG);

    // roadside grass
    display.fillRect(0, 0, (w - laneSpacing*2)/2, h, COL_GRASS);
    display.fillRect(w - (w - laneSpacing*2)/2, 0, (w - laneSpacing*2)/2, h, COL_GRASS);

    // road - center rectangle
    int roadW = laneSpacing * LANES + 48;
    int rx = (w - roadW) / 2;
    display.fillRect(rx, 0, roadW, h, COL_ROAD);

    // lane divider lines (dashed)
    for (int l=1; l<LANES; ++l) {
      int lx = rx + l * (roadW / LANES);
      for (int yline = -((int)(now/8)%20); yline < h; yline += 28) {
        display.fillRect(lx - 2, yline + 8, 4, 14, display.color565(220,220,180));
      }
    }

    // moving roadside posts to visualize speed
    for (int i=0;i<12;i++) {
      int yy = ((int)(now/6) + i*48) % (h + 48) - 48;
      display.fillRect(rx - 6, yy, 4, 12, display.color565(180,180,180));
      display.fillRect(rx + roadW + 2, yy, 4, 12, display.color565(180,180,180));
    }

    // draw obstacles/enemies
    for (int i=0;i<MAX_OBS;i++) if (obs[i].active) {
      int ox = laneX[obs[i].lane];
      int oy = (int)obs[i].y;
      if (obs[i].isPower) {
        if (obs[i].type == 1) {
          // coin
          display.fillCircle(ox+8, oy+6, 4, display.color565(255,215,0));
          display.drawCircle(ox+8, oy+6, 4, display.color565(200,160,0));
        } else if (obs[i].type == 2) {
          // shield box
          display.drawRect(ox+2, oy+2, 12, 12, COL_SHIELD);
          display.fillRect(ox+5, oy+5, 6, 6, COL_SHIELD);
        }
      } else {
        // enemy car (bitmap)
        drawBitmap16(ox, oy, enemyCarBmp, COL_ENEMY);
        // headlights
        display.fillRect(ox+2, oy+12, 3, 2, display.color565(255,255,200));
        display.fillRect(ox+11, oy+12, 3, 2, display.color565(255,255,200));
      }
    }

    // draw player car (improved)
    int px = playerX;
    int py = playerY;
    drawBitmap16(px, py, playerCarBmp, COL_PLAYER);
    // windows
    display.fillRect(px+4, py+4, 8, 4, display.color565(40,40,80));
    // exhaust when accelerating
    if (accel) {
      emitPart(px+8, py+18, display.color565(255,180,60), 8);
    }
    // shield ring
    if (shield) {
      display.drawCircle(px+8, py+8, 12, COL_SHIELD);
    }

    // draw particles
    for (int i=0;i<MAX_PART;i++) if (parts[i].life>0) {
      display.drawPixel(parts[i].x, parts[i].y, parts[i].col);
    }

    // HUD
    display.setTextSize(1);
    display.setCursor(2,1);
    display.print("S:");
    display.print(score);
    display.setCursor(2,12);
    display.print("C:");
    display.print(coins);
    display.setCursor(2,22);
    display.print("L:");
    display.print(lives);
    display.setCursor(w-70,1);
    display.print("SPD:");
    display.print((int)(speed * 120));
    display.print("km/h");
    if (shield) {
      display.setCursor(w-70, 12);
      display.print("SHIELD");
    }

    // visual combo indicator
    if (combo > 1) {
      display.setTextSize(2);
      display.setCursor(w/2 - 18, 8);
      display.print("x");
      display.print(combo);
    }

    display.display();
  }
}

void geometryDash(void) {
  const int playerSize = 5;
  int playerY = SCREEN_HEIGHT - 10 - playerSize;
  int score = 0;
  bool gameOver = false;
  bool isJumping = false;
  int jumpVelocity = 0;
  const int gravity = 1;
  const int jumpPower = -7;
  const int groundLevel = SCREEN_HEIGHT - 10 - playerSize;
  
  struct Obstacle { int x; int type; bool active; };
  Obstacle obstacles[8];
  for (int i = 0; i < 8; i++) obstacles[i].active = false;
  
  unsigned long lastSpawn = 0;
  unsigned long gameStartTime = millis();
  int speed = 2;
  int baseSpeed = 2;
  bool spacePressed = false;
  
  while (!gameOver) {
    unsigned long now = millis();
    
    if (button_is_pressed(btn1, false) || button_is_pressed(btn5, false) || button_is_pressed(btn4, false)) {
      if (!spacePressed && !isJumping) {
        isJumping = true;
        jumpVelocity = jumpPower;
        spacePressed = true;
      }
    } else {
      spacePressed = false;
    }
    
    if (button_is_pressed(btn8)) return;
    
    if (isJumping) {
      jumpVelocity += gravity;
      playerY += jumpVelocity;
      
      if (playerY >= groundLevel) {
        playerY = groundLevel;
        isJumping = false;
        jumpVelocity = 0;
      }
    }
    
    baseSpeed = 3 + (score / 15);
    speed = baseSpeed + ((now - gameStartTime) / 10000);
    
    if (now - lastSpawn > max(600, 1000 - score * 8)) {
      for (int i = 0; i < 8; i++) {
        if (!obstacles[i].active) {
          obstacles[i].x = SCREEN_WIDTH;
          obstacles[i].type = random(0, 5);
          obstacles[i].active = true;
          lastSpawn = now;
          break;
        }
      }
    }
    
    for (int i = 0; i < 8; i++) {
      if (obstacles[i].active) {
        obstacles[i].x -= speed;
        
        if (obstacles[i].x < -10) {
          obstacles[i].active = false;
          score++;
        }
      }
    }
    
    int playerX = 8;
    int playerWidth = playerSize;
    
    for (int i = 0; i < 8; i++) {
      if (obstacles[i].active) {
        int obsX = obstacles[i].x;
        int obsWidth = 5;
        int obsHeight = 0;
        int obsY = groundLevel;
        
        if (obstacles[i].type == 0) {
          obsHeight = 5;
        } else if (obstacles[i].type == 1) {
          obsHeight = 8;
        } else if (obstacles[i].type == 2) {
          obsHeight = 11;
        } else if (obstacles[i].type == 3) {
          obsHeight = 6;
          obsY = groundLevel - 8;
        } else {
          obsHeight = 4;
          obsY = groundLevel - 12;
        }
        
        if (playerX < obsX + obsWidth &&
            playerX + playerWidth > obsX &&
            playerY < obsY + obsHeight &&
            playerY + playerSize > obsY) {
          gameOver = true;
        }
      }
    }
    
    display.fillScreen(colourBG);
    
    display.drawLine(0, SCREEN_HEIGHT - 10, SCREEN_WIDTH, SCREEN_HEIGHT - 10, GREEN);
    display.drawLine(0, SCREEN_HEIGHT - 9, SCREEN_WIDTH, SCREEN_HEIGHT - 9, GREEN);
    
    display.drawLine(0, 0, SCREEN_WIDTH, 0, colourTEXT);
    display.drawLine(0, 8, SCREEN_WIDTH, 8, colourTEXT);
    
    display.fillRect(playerX, playerY, playerSize, playerSize, RED);
    display.drawPixel(playerX + 3, playerY - 1, YELLOW);
    
    for (int i = 0; i < 8; i++) {
      if (obstacles[i].active && obstacles[i].x > -10 && obstacles[i].x < SCREEN_WIDTH) {
        int obsX = obstacles[i].x;
        int obsWidth = 5;
        int obsHeight = 0;
        int obsY = groundLevel;
        
        if (obstacles[i].type == 0) {
          obsHeight = 5;
          display.fillRect(obsX, obsY, obsWidth, obsHeight, GREEN);
        } else if (obstacles[i].type == 1) {
          obsHeight = 8;
          display.fillRect(obsX, obsY, obsWidth, obsHeight, GREEN);
          display.drawPixel(obsX + 2, obsY - 1, BROWN);
        } else if (obstacles[i].type == 2) {
          obsHeight = 11;
          display.fillRect(obsX, obsY, obsWidth, obsHeight, GREEN);
          display.drawPixel(obsX + 2, obsY - 1, BROWN);
          display.drawPixel(obsX + 2, obsY - 2, BROWN);
        } else if (obstacles[i].type == 3) {
          obsHeight = 6;
          obsY = groundLevel - 8;
          display.fillRect(obsX, obsY, obsWidth, obsHeight, GREEN);
          display.drawPixel(obsX + 1, obsY - 1, BROWN);
          display.drawPixel(obsX + 3, obsY - 1, BROWN);
        } else {
          obsHeight = 4;
          obsY = groundLevel - 12;
          display.fillRect(obsX, obsY, obsWidth, obsHeight, GREEN);
          display.drawPixel(obsX + 1, obsY - 1, BROWN);
          display.drawPixel(obsX + 3, obsY - 1, BROWN);
          display.drawPixel(obsX + 2, obsY - 2, BROWN);
        }
      }
    }
    
    display.setTextSize(1);
    display.setCursor(2, 1);
    display.print("Scr: ");
    display.print(score);
    display.setCursor(80, 1);
    display.print("Spd:");
    display.print(speed);
    
    display.display();
    delay(20);
  }
  
  unsigned long finalTime = (millis() - gameStartTime) / 1000;
  
  display.fillScreen(colourBG);
  display.drawLine(0, 20, SCREEN_WIDTH, 20, colourTEXT);
  display.drawLine(0, 45, SCREEN_WIDTH, 45, colourTEXT);
  
  display.setTextSize(2);
  display.setCursor(8, 0);
  display.print("Crashed!");
  
  display.setTextSize(1);
  display.setCursor(10, 25);
  display.print("Score: ");
  display.print(score);
  
  display.setCursor(10, 35);
  display.print("Speed: ");
  display.print(speed);
  
  display.setCursor(10, 50);
  display.print("Time: ");
  display.print(finalTime);
  display.print("s");
  
  display.display();
  
  while (!a_button_is_pressed()) {
    delay(50);
  }
}

void flightSim() {
  int w = display.width();
  int h = display.height();

  const float g = 9.81f;
  const float rho = 1.225f;
  const float S = 16.2f;
  const float mass = 1200.0f;
  const float maxThrust = 8000.0f;
  const float deg2rad = 3.14159265f / 180.0f;
  const float rad2deg = 180.0f / 3.14159265f;

  float x = 0.0f;
  float y = 0.0f;
  float alt = 0.0f;
  float V = 0.0f;
  float vz = 0.0f;
  float heading = 0.0f;
  float pitch = 0.0f;
  float roll = 0.0f;
  float throttle = 0.0f;
  bool onGround = true;

  const float CL0 = 0.25f;
  const float CLalpha = 5.0f;
  const float Cd0 = 0.02f;
  const float k = 0.045f;

  unsigned long last = millis();
  const unsigned long FRAME_MS = 40;

  auto clampf = [&](float v, float a, float b)->float { if (v < a) return a; if (v > b) return b; return v; };
  auto rotate = [&](int cx, int cy, float ang, int x0, int y0, int &rx, int &ry){
    float s = sinf(ang), c = cosf(ang);
    float dx = x0 - cx, dy = y0 - cy;
    rx = cx + (int)(dx * c - dy * s);
    ry = cy + (int)(dx * s + dy * c);
  };

  const int runwayCenterX = w/2;
  const float runwayLength = 3000.0f;

  V = 0.0f;
  alt = 0.0f;
  onGround = true;
  throttle = 0.0f;
  pitch = 0.0f;
  roll = 0.0f;
  heading = 0.0f;

  while (true) {
    unsigned long now = millis();
    unsigned long dt_ms = now - last;
    if (dt_ms < FRAME_MS) { delay(FRAME_MS - dt_ms); now = millis(); dt_ms = now - last; }
    last = now;
    float dt = dt_ms / 1000.0f;

    if (button_is_pressed(btn5, true)) return;

    bool ctl_left = button_is_pressed(btn1, false);
    bool ctl_right = button_is_pressed(btn3, false);
    bool ctl_up = button_is_pressed(btn2, false);
    bool ctl_down = button_is_pressed(btn6, false);

    if (button_is_pressed(btn4, true)) { throttle = clampf(throttle + 0.10f, 0.0f, 1.0f); }
    if (button_is_pressed(btn8, true)) { throttle = clampf(throttle - 0.10f, 0.0f, 1.0f); }

    if (ctl_left) roll -= 30.0f * dt; else if (ctl_right) roll += 30.0f * dt; else roll *= 0.985f;
    if (ctl_up) pitch += 15.0f * dt; else if (ctl_down) pitch -= 15.0f * dt; else pitch *= 0.995f;

    roll = clampf(roll, -45.0f, 45.0f);
    pitch = clampf(pitch, -12.0f, 18.0f);

    float Thrust = throttle * maxThrust;
    float flightPathDeg = (V > 0.1f) ? rad2deg * atan2f(vz, V) : 0.0f;
    float alphaDeg = pitch - flightPathDeg;
    float alpha = alphaDeg * deg2rad;

    float CL = CL0 + CLalpha * alpha;
    if (alphaDeg > 16.0f) CL *= 0.55f;
    if (alphaDeg < -10.0f) CL *= 0.7f;

    float dynamicPressure = 0.5f * rho * V * V;
    float Lift = dynamicPressure * S * CL;
    float Cd = Cd0 + k * CL * CL;
    float Drag = dynamicPressure * S * Cd;

    float ax = (Thrust - Drag) / mass;
    float az = (Lift - mass * g) / mass;

    if (onGround) {
      float rollingFriction = 0.03f * mass * g;
      float frictionAcc = rollingFriction / mass;
      ax -= (V > 0.5f) ? frictionAcc * (V / (V + 5.0f)) : 0.0f;
      if (Lift < mass * g * 0.02f) az = 0.0f;
    }

    V += ax * dt;
    if (V < 0.0f) V = 0.0f;
    vz += az * dt;
    alt += vz * dt;

    float rollRad = roll * deg2rad;
    float turnRate = 0.0f;
    if (V > 1.0f) turnRate = g * tanf(rollRad) / V;
    heading += turnRate * dt * rad2deg;
    while (heading >= 360.0f) heading -= 360.0f;
    while (heading < 0.0f) heading += 360.0f;

    x += V * cosf(heading * deg2rad) * dt;
    y += V * sinf(heading * deg2rad) * dt;

    if (alt <= 0.01f) {
      if (!onGround) { }
      onGround = true;
      alt = 0.0f;
      vz = 0.0f;
      float Vr = sqrtf((2.0f * mass * g) / (rho * S * (CL0 + CLalpha * 5.0f * deg2rad)));
      if (Lift > mass * g && pitch > 5.0f && V > 0.8f * Vr) {
        onGround = false;
        alt = 0.6f;
        vz = 1.0f;
      } else {
        V *= 0.999f;
      }
    } else {
      onGround = false;
    }

    bool stalled = (alphaDeg > 18.0f && V < 25.0f);

    display.fillScreen(display.color565(12, 18, 36));

    int horizonY = h/3 - (int)(pitch * 3.0f);
    float ang = -roll * deg2rad;
    int cx = w/2;
    int cy = horizonY;

    for (int yy = 0; yy < h; yy += 6) {
      int shade = 40 + (yy < horizonY ? (horizonY - yy)/3 : 0);
      uint16_t col = (yy < horizonY) ? display.color565(30, clampf(shade,80,220), 240) : display.color565(20, clampf(40 + (yy - horizonY)/6, 30, 120), 30);
      display.drawFastHLine(0, yy, w, col);
    }

    for (int a = -20; a <= 20; a += 10) {
      float angLine = ang;
      float pitchOffset = (a - pitch) * 3.0f;
      int lx = -w, ly = (int)(cy + pitchOffset);
      int rx = w*2, ry = ly;
      int rx1, ry1, rx2, ry2;
      rotate(cx, cy, angLine, lx, ly, rx1, ry1);
      rotate(cx, cy, angLine, rx, ry, rx2, ry2);
      display.drawLine(rx1, ry1, rx2, ry2, display.color565(220,220,200));
      char buf[8];
      sprintf(buf, "%+d", a);
      display.setTextSize(1);
      display.setCursor(clampf((float)(rx2+2), 0, w-20), clampf((float)ry2-3, 0, h-8));
      display.print(buf);
    }

    int vanishY = cy;
    int topHalf = clampf(6.0f + 600.0f / (10.0f + alt*0.2f), 6.0f, (float)(w/4));
    int botHalf = w/5;
    for (int i = 0; i < 30; i++) {
      float t = i / 30.0f;
      int yline = vanishY + (int)(t * (h - vanishY - 12));
      float half = topHalf * (1.0f - t) + botHalf * t;
      int lx = cx - (int)(half * (1.0f + 0.15f * sinf(t * 3.1415f + ang)));
      int rx = cx + (int)(half * (1.0f - 0.15f * sinf(t * 3.1415f + ang)));
      int rxl, ryl, rxr, ryr;
      rotate(cx, vanishY, ang, lx, yline, rxl, ryl);
      rotate(cx, vanishY, ang, rx, yline, rxr, ryr);
      display.drawLine(rxl, ryl, rxr, ryr, display.color565(80,80,80));
      if ((i % 5) == 0) display.fillRect((rxl+rxr)/2 - 2, ryl - 2, 4, 6, display.color565(255,255,200));
    }

    int shipX = w/2;
    int shipY = h - 28;
    int bodyW = 10 + (int)clampf(alt/30.0f, 0, 8);
    int bodyH = 10;
    int noseY = shipY - (int)(pitch * 0.8f);

    int lwx = shipX - 20 - (int)(alt/20.0f);
    int rwx = shipX + 20 + (int)(alt/20.0f);
    int wingY = shipY + 2 - (int)(pitch * 0.4f);

    int lxr, lyr, rxr, ryr;
    rotate(shipX, shipY, -roll * deg2rad * 0.6f, lwx, wingY, lxr, lyr);
    rotate(shipX, shipY, -roll * deg2rad * 0.6f, rwx, wingY, rxr, ryr);

    display.fillTriangle(lxr, lyr, rxr, ryr, shipX, noseY, display.color565(200,200,230));
    display.fillRect(shipX - bodyW/2, noseY, bodyW, bodyH, display.color565(180,180,230));
    display.fillRect(shipX - 2, noseY - 8, 4, 6, display.color565(220,220,255));
    display.drawLine(shipX - 2, noseY - 6, shipX + 2, noseY - 6, display.color565(120,120,255));
    display.fillRect(shipX - 2, shipY + 6, bodyW, 3, display.color565(120,120,120));

    if (alt < 40.0f) {
      int shadowX = cx;
      int shadowY = h - 32 - (int)(alt * 0.3f);
      display.fillRect(shadowX - 6, shadowY, 12, 4, display.color565(20,20,20));
    }

    if (onGround) {
      display.setTextSize(1);
      display.setCursor(w/2 - 68, h - 46);
      display.print("ON RUNWAY");
    } else {
      if (stalled) {
        display.setTextSize(2);
        display.setCursor(w/2 - 28, 6);
        display.print("STALL");
      }
    }

    display.setTextSize(1);
    display.setCursor(2, 2);
    display.print("SPD:");
    display.print((int)(V * 3.6f));
    display.print("km/h");
    display.setCursor(2, 12);
    display.print("ALT:");
    display.print((int)alt);
    display.print("m");
    display.setCursor(2, 22);
    display.print("THR:");
    display.print((int)(throttle * 100));
    display.print("%");

    display.setCursor(w - 72, 2);
    display.print("PIT:");
    display.print((int)pitch);
    display.setCursor(w - 72, 12);
    display.print("ROL:");
    display.print((int)roll);
    display.setCursor(w - 72, 22);
    display.print("HDG:");
    display.print((int)heading);

    display.display();
  }
}
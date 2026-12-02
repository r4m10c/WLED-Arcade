#include <cassert>
#include <iostream>
#include <set>

#include "usermod_wled_arcade.h"

static int g_testsRun = 0;
static int g_testsFailed = 0;

#define EXPECT_TRUE(cond, msg) do { \
  g_testsRun++; \
  if (!(cond)) { \
    std::cerr << "[FAIL] " << __func__ << ":" << __LINE__ << " -> " << (msg) << "\n"; \
    g_testsFailed++; \
  } \
} while(0)

#define EXPECT_EQ(a, b, msg) do { \
  g_testsRun++; \
  if ((a) != (b)) { \
    std::cerr << "[FAIL] " << __func__ << ":" << __LINE__ << " -> " << (msg) \
              << " (got " << (a) << ", expected " << (b) << ")\n"; \
    g_testsFailed++; \
  } \
} while(0)

class WledArcadeTestSuite {
public:
  static void testHidReportPacking() {
    EXPECT_EQ(sizeof(XboxBleReport), (size_t)16, "XboxBleReport must be exactly 16 packed bytes");

    XboxBleUsermod mod;
    mod.setup();
    uint8_t raw[16] = {0};
    // Left stick X = 65535 (0xFFFF), Left stick Y = 0, RT = 1023 (0x03FF), D-Pad = 3 (Right), A button = 0x01, View = 0x04
    raw[0] = 0xFF; raw[1] = 0xFF;
    raw[10] = 0xFF; raw[11] = 0x03;
    raw[12] = 3;
    raw[13] = 0x01;
    raw[14] = 0x04;
    XboxBleUsermod::notifyCallback(nullptr, raw, 16, true);
    EXPECT_TRUE(mod.hasNewReport, "notifyCallback sets hasNewReport");
    EXPECT_EQ(mod.latestReport.lx, (uint16_t)65535, "lx unpacked");
    EXPECT_EQ(mod.latestReport.rt, (uint16_t)1023, "rt unpacked");
    EXPECT_EQ(mod.latestReport.dpad, (uint8_t)3, "dpad unpacked");
    EXPECT_EQ(mod.latestReport.buttonsLo, (uint8_t)0x01, "buttonsLo unpacked");
    EXPECT_EQ(mod.latestReport.buttonsHi, (uint8_t)0x04, "buttonsHi unpacked");

    // Reject truncated <15 byte HID packets safely
    mod.hasNewReport = false;
    XboxBleUsermod::notifyCallback(nullptr, raw, 10, true);
    EXPECT_TRUE(!mod.hasNewReport, "Truncated <15 byte packet ignored");
  }

  static void testCoordinateMapper8x32() {
    XboxBleUsermod mod;
    mod.customColumnMajor = true;
    mod.customSerpentine = true;
    EXPECT_EQ(mod.xyToIndex(0, 0), (uint16_t)0, "Col 0 Row 0 -> 0");
    EXPECT_EQ(mod.xyToIndex(0, 7), (uint16_t)7, "Col 0 Row 7 -> 7");
    EXPECT_EQ(mod.xyToIndex(1, 7), (uint16_t)8, "Serpentine Col 1 Row 7 -> 8");
    EXPECT_EQ(mod.xyToIndex(1, 0), (uint16_t)15, "Serpentine Col 1 Row 0 -> 15");
    EXPECT_EQ(mod.xyToIndex(31, 0), (uint16_t)255, "Serpentine Col 31 Row 0 -> 255");

    // Verify all 256 (x,y) pairs map bijectively to 0..255
    std::set<uint16_t> seen;
    for (uint8_t x = 0; x < 32; x++) {
      for (uint8_t y = 0; y < 8; y++) {
        uint16_t idx = mod.xyToIndex(x, y);
        EXPECT_TRUE(idx < 256, "Index within 0..255");
        seen.insert(idx);
      }
    }
    EXPECT_EQ(seen.size(), (size_t)256, "Serpentine 8x32 mapping is a bijection over 256 LEDs");

    // Row-major serpentine bijection check
    mod.customColumnMajor = false;
    seen.clear();
    for (uint8_t x = 0; x < 32; x++) {
      for (uint8_t y = 0; y < 8; y++) seen.insert(mod.xyToIndex(x, y));
    }
    EXPECT_EQ(seen.size(), (size_t)256, "Row-major serpentine 32x8 mapping is a bijection over 256 LEDs");
  }

  static void testSnakeMechanics() {
    XboxBleUsermod mod;
    mod.setup();
    mod.activeMode = XboxBleUsermod::MODE_SNAKE;
    mod.resetSnakeGame();

    EXPECT_EQ(mod.snakeLen, (uint16_t)3, "Snake starts length 3");
    EXPECT_EQ(mod.snakeScore, (uint16_t)0, "Snake starts score 0");
    EXPECT_TRUE(!mod.snakeGameOver, "Snake starts alive");

    // 180-degree reversal must be ignored
    mod.queueSnakeDirection(XboxBleUsermod::DIR_LEFT);
    EXPECT_EQ(mod.nextSnakeDir, XboxBleUsermod::DIR_RIGHT, "Cannot reverse 180 degrees from RIGHT to LEFT");

    // Place food directly ahead and step
    mod.foodPos = { (int8_t)(mod.snakeBody[0].x + 1), mod.snakeBody[0].y };
    mod.stepSnakeGame();
    EXPECT_EQ(mod.snakeLen, (uint16_t)4, "Eating food grows snake to 4");
    EXPECT_EQ(mod.snakeScore, (uint16_t)1, "Eating food increments score to 1");
    EXPECT_EQ(mod.snakeHighScore, (uint16_t)1, "High score updates to 1");

    // Wall wrap-around test
    mod.snakeWallWrap = true;
    mod.snakeBody[0] = { 31, 4 };
    mod.snakeBody[1] = { 30, 4 };
    mod.snakeBody[2] = { 29, 4 };
    mod.snakeBody[3] = { 28, 4 };
    mod.snakeDir = XboxBleUsermod::DIR_RIGHT;
    mod.nextSnakeDir = XboxBleUsermod::DIR_RIGHT;
    mod.foodPos = { 10, 1 };
    mod.stepSnakeGame();
    EXPECT_TRUE(!mod.snakeGameOver, "Wrap-around does not crash on x=31");
    EXPECT_EQ(mod.snakeBody[0].x, (int8_t)0, "Wrapped from x=31 to x=0");

    // Fatal wall test
    mod.snakeWallWrap = false;
    mod.snakeBody[0] = { 31, 4 };
    mod.snakeBody[1] = { 30, 4 };
    mod.stepSnakeGame();
    EXPECT_TRUE(mod.snakeGameOver, "Wall collision triggers game over when wallWrap=false");

    // Self-collision test
    mod.resetSnakeGame();
    mod.snakeLen = 5;
    mod.snakeBody[0] = { 10, 4 };
    mod.snakeBody[1] = { 10, 5 };
    mod.snakeBody[2] = { 11, 5 };
    mod.snakeBody[3] = { 11, 4 };
    mod.snakeBody[4] = { 11, 3 };
    mod.snakeDir = XboxBleUsermod::DIR_UP;
    mod.nextSnakeDir = XboxBleUsermod::DIR_RIGHT;
    mod.foodPos = { 0, 0 };
    mod.stepSnakeGame();
    EXPECT_TRUE(mod.snakeGameOver, "Hitting own body triggers game over");

    // Power-up spawn test: bonus must always be 2 or 3 and never overlap snake or food
    mod.resetSnakeGame();
    bool saw2 = false, saw3 = false;
    for (int trial = 0; trial < 40; trial++) {
      mod.snakePowerUpActive = false;
      mod.spawnSnakePowerUp();
      EXPECT_TRUE(mod.snakePowerUpActive, "Power-up becomes active on spawn");
      EXPECT_TRUE(mod.snakePowerUpBonus == 2 || mod.snakePowerUpBonus == 3, "Power-up grants 2 or 3 extra length");
      if (mod.snakePowerUpBonus == 2) saw2 = true;
      if (mod.snakePowerUpBonus == 3) saw3 = true;
      bool overlapsFood = (mod.snakePowerUpPos.x == mod.foodPos.x && mod.snakePowerUpPos.y == mod.foodPos.y);
      EXPECT_TRUE(!overlapsFood, "Power-up never spawns on top of regular food");
      bool overlapsSnake = false;
      for (uint16_t i = 0; i < mod.snakeLen; i++) {
        if (mod.snakeBody[i].x == mod.snakePowerUpPos.x && mod.snakeBody[i].y == mod.snakePowerUpPos.y) overlapsSnake = true;
      }
      EXPECT_TRUE(!overlapsSnake, "Power-up never spawns on top of snake");
    }
    EXPECT_TRUE(saw2 && saw3, "Random power-up produces both +2 and +3 length bonuses");

    // Eating +3 power-up smoothly grows snake by 3 over 3 steps and adds +3 score
    mod.resetSnakeGame();
    g_mockMillis = 1000;
    mod.foodPos = { 0, 0 };
    mod.snakePowerUpActive = true;
    mod.snakePowerUpBonus = 3;
    mod.snakePowerUpSpawnMs = 1000;
    mod.snakePowerUpPos = { (int8_t)(mod.snakeBody[0].x + 1), mod.snakeBody[0].y };
    mod.stepSnakeGame();
    EXPECT_TRUE(!mod.snakePowerUpActive, "Power-up clears once eaten");
    EXPECT_EQ(mod.snakeScore, (uint16_t)3, "Eating +3 power-up awards 3 points");
    EXPECT_EQ(mod.snakeLen, (uint16_t)4, "Step 1 after +3 power-up grows length 3 -> 4");
    EXPECT_EQ(mod.snakePendingGrowth, (uint8_t)2, "2 segments of pending growth remain");
    mod.stepSnakeGame();
    EXPECT_EQ(mod.snakeLen, (uint16_t)5, "Step 2 grows length 4 -> 5");
    mod.stepSnakeGame();
    EXPECT_EQ(mod.snakeLen, (uint16_t)6, "Step 3 grows length 5 -> 6");
    EXPECT_EQ(mod.snakePendingGrowth, (uint8_t)0, "All +3 pending growth applied cleanly");
    mod.stepSnakeGame();
    EXPECT_EQ(mod.snakeLen, (uint16_t)6, "No extra growth once pending growth reaches 0");

    // Eating +2 power-up smoothly grows snake by 2 over 2 steps
    mod.resetSnakeGame();
    g_mockMillis = 2000;
    mod.foodPos = { 0, 0 };
    mod.snakePowerUpActive = true;
    mod.snakePowerUpBonus = 2;
    mod.snakePowerUpSpawnMs = 2000;
    mod.snakePowerUpPos = { (int8_t)(mod.snakeBody[0].x + 1), mod.snakeBody[0].y };
    mod.stepSnakeGame();
    mod.stepSnakeGame();
    EXPECT_EQ(mod.snakeLen, (uint16_t)5, "Eating +2 power-up grows length 3 -> 5 over 2 steps");
    EXPECT_EQ(mod.snakeScore, (uint16_t)2, "Eating +2 power-up awards 2 points");

    // Power-up auto-spawn via cooldown & lifetime expiration test
    mod.resetSnakeGame();
    g_mockMillis = 3000;
    mod.snakePowerUpCooldown = 1;
    mod.foodPos = { (int8_t)(mod.snakeBody[0].x + 1), mod.snakeBody[0].y };
    mod.stepSnakeGame();
    EXPECT_TRUE(mod.snakePowerUpActive, "Power-up spawns automatically when food cooldown hits 0");
    g_mockMillis = 3000 + XboxBleUsermod::SNAKE_POWERUP_LIFETIME_MS + 100;
    mod.foodPos = { 0, 0 };
    mod.stepSnakeGame();
    EXPECT_TRUE(!mod.snakePowerUpActive, "Unclaimed power-up expires after SNAKE_POWERUP_LIFETIME_MS");

    // Power-up growth near MAX_SNAKE_LEN must clamp safely without buffer overflow
    mod.resetSnakeGame();
    mod.snakeLen = XboxBleUsermod::MAX_SNAKE_LEN - 1;
    for (uint16_t i = 0; i < mod.snakeLen; i++) mod.snakeBody[i] = { (int8_t)(i % 32), (int8_t)(i / 32) };
    mod.snakeBody[0] = { 10, 4 };
    mod.snakeDir = XboxBleUsermod::DIR_RIGHT;
    mod.nextSnakeDir = XboxBleUsermod::DIR_RIGHT;
    mod.snakePendingGrowth = 3;
    mod.foodPos = { 0, 0 };
    // Ensure ahead cell (11, 4) is free of collision for this clamp check
    for (uint16_t i = 0; i < mod.snakeLen; i++) {
      if (mod.snakeBody[i].x == 11 && mod.snakeBody[i].y == 4) mod.snakeBody[i] = { 30, 7 };
    }
    mod.stepSnakeGame();
    EXPECT_EQ(mod.snakeLen, XboxBleUsermod::MAX_SNAKE_LEN, "Snake length safely clamps at MAX_SNAKE_LEN");

    // Snake color palette tests: all 6 palettes render non-zero colors & cycle via LB/RB + JSON/Config
    mod.resetSnakeGame();
    for (uint8_t p = 0; p < XboxBleUsermod::SNAKE_PAL_COUNT; p++) {
      mod.snakePalette = p;
      uint32_t headCol = mod.getSnakeSegmentColor(0);
      uint32_t bodyCol = mod.getSnakeSegmentColor(2);
      EXPECT_TRUE(headCol != 0, "Snake head color is non-zero for every palette");
      EXPECT_TRUE(bodyCol != 0, "Snake body color is non-zero for every palette");
    }

    // LB/RB controller cycling wraps cleanly in both directions
    XboxBleReport rep = {32768, 32768, 32768, 32768, 0, 0, 0, 0, 0, 0};
    mod.snakePalette = XboxBleUsermod::SNAKE_PAL_RAINBOW;
    mod.processSnakeInput(rep, 0x80, 0); // RB -> next (1)
    EXPECT_EQ(mod.snakePalette, (uint8_t)XboxBleUsermod::SNAKE_PAL_NEON, "RB advances Snake palette to Neon");
    mod.processSnakeInput(rep, 0x40, 0); // LB -> prev (0)
    EXPECT_EQ(mod.snakePalette, (uint8_t)XboxBleUsermod::SNAKE_PAL_RAINBOW, "LB steps Snake palette back to Rainbow");
    mod.processSnakeInput(rep, 0x40, 0); // LB wraps around to WLED (5)
    EXPECT_EQ(mod.snakePalette, (uint8_t)XboxBleUsermod::SNAKE_PAL_WLED, "LB wraps from 0 to last Snake palette");

    // JSON API selection & out-of-range guard + config persistence
    JsonObject root;
    JsonObject xb = root.createNestedObject("xbox");
    xb["snakePal"] = (int)XboxBleUsermod::SNAKE_PAL_INFERNO;
    mod.readFromJsonState(root);
    EXPECT_EQ(mod.snakePalette, (uint8_t)XboxBleUsermod::SNAKE_PAL_INFERNO, "JSON snakePal selects Inferno");

    xb["snakePal"] = 99; // invalid out-of-range value must be ignored
    mod.readFromJsonState(root);
    EXPECT_EQ(mod.snakePalette, (uint8_t)XboxBleUsermod::SNAKE_PAL_INFERNO, "Out-of-range snakePal is ignored");

    JsonObject cfgRoot;
    mod.addToConfig(cfgRoot);
    mod.snakePalette = XboxBleUsermod::SNAKE_PAL_RAINBOW;
    mod.readFromConfig(cfgRoot);
    EXPECT_EQ(mod.snakePalette, (uint8_t)XboxBleUsermod::SNAKE_PAL_INFERNO, "Snake palette round-trips through WLED config");
  }

  static void testTetrisMechanics() {
    XboxBleUsermod mod;
    mod.setup();
    mod.activeMode = XboxBleUsermod::MODE_TETRIS;
    mod.resetTetrisGame();

    EXPECT_TRUE(!mod.tetrisGameOver, "Tetris starts alive");
    EXPECT_EQ(mod.tetrisScore, (uint16_t)0, "Tetris starts score 0");

    // Verify all 7 pieces x 4 rotations have exactly 4 set bits!
    for (int p = 0; p < 7; p++) {
      for (int r = 0; r < 4; r++) {
        uint16_t mask = TETROMINO_SHAPES[p][r];
        int bits = 0;
        for (int b = 0; b < 16; b++) if (mask & (1u << b)) bits++;
        EXPECT_EQ(bits, 4, "Every tetromino bitmask must have exactly 4 blocks");
      }
    }

    // Wall kick test at left edge (x = -1 with I-piece vertical -> horizontal)
    mod.curPieceType = 0; // I piece
    mod.curRotation = 1;  // vertical
    mod.curPieceX = -1;
    mod.curPieceY = 5;
    mod.rotateTetrisPiece(1);
    EXPECT_TRUE(!mod.tetrisCheckCollision(mod.curPieceX, mod.curPieceY, mod.curRotation), "Wall-kicked piece is collision-free");

    // Line clear test: fill bottom row 31 except col 0..3, drop horizontal I-piece into row 31
    memset(mod.tetrisBoard, 0, sizeof(mod.tetrisBoard));
    for (int c = 4; c < 8; c++) mod.tetrisBoard[31][c] = 2;
    mod.tetrisBoard[30][5] = 3; // Marker block on row 30 that should shift down to row 31
    mod.curPieceType = 0; // I-piece: rot 0 mask 0x0F00 occupies row r=1, cols 0..3
    mod.curRotation = 0;
    mod.curPieceX = 0;
    mod.curPieceY = 30; // r=1 lands on row 31, cols 0..3
    mod.lockTetrisPieceAndClearLines();
    EXPECT_EQ(mod.tetrisLines, (uint16_t)1, "Cleared 1 full line");
    EXPECT_EQ(mod.tetrisScore, (uint16_t)10, "1-line clear awards 10 points");
    EXPECT_EQ(mod.tetrisBoard[31][5], (uint8_t)3, "Row 30 shifted down into row 31 after clear");
    EXPECT_EQ(mod.tetrisBoard[30][5], (uint8_t)0, "Row 30 cleared after gravity shift");

    // 4-line Tetris clear test
    mod.resetTetrisGame();
    for (int r = 28; r <= 31; r++) {
      for (int c = 0; c < 7; c++) mod.tetrisBoard[r][c] = 1; // col 7 empty
    }
    mod.tetrisBoard[27][3] = 5; // marker above the 4 full rows
    mod.curPieceType = 0; // I-piece rot 1 (0x2222) occupies col c=2, rows 0..3
    mod.curRotation = 1;
    mod.curPieceX = 5; // c=2 -> bx=7
    mod.curPieceY = 28; // rows 28..31
    mod.lockTetrisPieceAndClearLines();
    EXPECT_EQ(mod.tetrisLines, (uint16_t)4, "4-line Tetris clear counted 4 lines");
    EXPECT_EQ(mod.tetrisScore, (uint16_t)100, "4-line Tetris awards 100 points");
    EXPECT_EQ(mod.tetrisBoard[31][3], (uint8_t)5, "Row 27 shifted down 4 rows to row 31");
    EXPECT_EQ(mod.tetrisBoard[28][0], (uint8_t)0, "Cleared rows are empty");

    // Top-out Game Over test
    for (int c = 0; c < 8; c++) mod.tetrisBoard[1][c] = 1;
    mod.spawnTetrisPiece();
    EXPECT_TRUE(mod.tetrisGameOver, "Spawning into blocked top rows triggers Tetris Game Over");
  }

  static void testPongMechanics() {
    XboxBleUsermod mod;
    mod.setup();
    mod.activeMode = XboxBleUsermod::MODE_PONG;
    mod.resetPongGame();

    // Paddle bounce test
    mod.pongLeftY = 2; // occupies y = 2,3,4
    mod.pongBallX = 1.3f;
    mod.pongBallY = 3.0f;
    mod.pongBallVX = -0.65f;
    mod.pongBallVY = 0.0f;
    mod.stepPongGame();
    EXPECT_TRUE(mod.pongBallVX > 0.0f, "Left paddle deflects ball rightward");

    // Score & Game Over at 7 points
    mod.pongScoreLeft = 6;
    mod.pongBallX = 32.0f;
    mod.pongBallVX = 0.65f;
    mod.stepPongGame();
    EXPECT_EQ(mod.pongScoreLeft, (uint8_t)7, "Left player reaches 7");
    EXPECT_TRUE(mod.pongGameOver, "Pong ends at win score 7");

    // 2-Player mode Right Stick control test
    mod.resetPongGame();
    mod.pongTwoPlayer = true;
    mod.pongRightY = 2;
    g_mockMillis += 100;
    XboxBleReport rep = {32768, 32768, 32768, 0, 0, 0, 0, 0, 0, 0}; // Right stick UP (ry=0)
    mod.processPongInput(rep, 0, 0);
    EXPECT_EQ(mod.pongRightY, (int8_t)1, "2P Pong Right Stick UP moves right paddle up");
  }

  static void testBreakoutMechanics() {
    XboxBleUsermod mod;
    mod.setup();
    mod.activeMode = XboxBleUsermod::MODE_BREAKOUT;
    mod.resetBreakoutGame();

    EXPECT_EQ(mod.breakoutLives, (uint8_t)3, "Breakout starts with 3 lives");
    EXPECT_EQ(mod.breakoutBricks[0], (uint8_t)0xFF, "First brick column fully populated");

    // Hit brick at x = 25, y = 3
    mod.breakoutBallX = 24.4f;
    mod.breakoutBallY = 3.0f;
    mod.breakoutBallVX = 0.65f;
    mod.breakoutBallVY = 0.0f;
    mod.stepBreakoutGame();
    EXPECT_EQ((mod.breakoutBricks[0] & (1 << 3)), 0, "Hit brick bit cleared");
    EXPECT_TRUE(mod.breakoutBallVX < 0.0f, "Ball bounces back leftward off brick");
    EXPECT_EQ(mod.breakoutScore, (uint16_t)5, "Brick hit awards 5 points");

    // Wave clear test: leave only 1 brick and hit it
    for (int c = 0; c < 6; c++) mod.breakoutBricks[c] = 0;
    mod.breakoutBricks[0] = (1 << 2);
    mod.breakoutBallX = 24.4f;
    mod.breakoutBallY = 2.0f;
    mod.breakoutBallVX = 0.65f;
    mod.breakoutBallVY = 0.0f;
    mod.stepBreakoutGame();
    EXPECT_EQ(mod.breakoutBricks[5], (uint8_t)0xFF, "Clearing last brick refills full wave");

    // Lose all 3 lives -> Game Over
    mod.breakoutLives = 1;
    mod.breakoutBallX = -0.5f;
    mod.breakoutBallVX = -0.65f;
    mod.stepBreakoutGame();
    EXPECT_EQ(mod.breakoutLives, (uint8_t)0, "Last life lost");
    EXPECT_TRUE(mod.breakoutGameOver, "Breakout ends when lives reach 0");
  }

  static void testScrollingMarqueeAndFont() {
    XboxBleUsermod mod;
    mod.setup();
    strip.isMatrix = true;
    mod.gameOverAnimMs = 0;

    // Verify all characters used in marquee have non-empty 5x7 glyphs
    const char* chars = "GAMEOVER!SCORE:0123456789P12WINS";
    for (size_t i = 0; chars[i]; i++) {
      uint8_t cols[5] = {0};
      mod.getGlyph5x7(chars[i], cols);
      uint8_t any = cols[0] | cols[1] | cols[2] | cols[3] | cols[4];
      EXPECT_TRUE(any != 0, std::string("Glyph non-empty for char ") + chars[i]);
    }

    // Scroll through full marquee cycle and verify pixels are rendered without out-of-bounds crash
    g_mockMillis = 1500;
    mod.renderScrollingGameOver(42);
    int litPixels = 0;
    for (int y = 0; y < 8; y++)
      for (int x = 0; x < 32; x++)
        if (strip.fb[y][x] != 0) litPixels++;
    EXPECT_TRUE(litPixels > 10, "Scrolling GAME OVER marquee lights pixels on 32x8 matrix");
  }

  static void testBleSingleClientReconnectAndCoex() {
    NimBLEDevice::resetMock();
    noWifiSleep = true;
    WiFi.sleepEnabled = false;
    g_mockWifiPs = 0;
    g_mockMillis = 4000;

    XboxBleUsermod mod;
    mod.setup();

    // 1. Discover first Xbox pad
    NimBLEAdvertisedDevice dev1;
    dev1.name = "Xbox Wireless Controller";
    dev1.addr = NimBLEAddress("aa:bb:cc:dd:ee:01");
    dev1.rssi = -52;
    mod.targetMac = "aa:bb:cc:dd:ee:01";
    mod.onDeviceFound(&dev1);
    EXPECT_TRUE(mod.shouldConnect, "Matching targetMac queues connection");

    // 2. Connect via loop() -> background task -> verifies WiFi Modem Sleep enabled for ESP32-S3 Coex!
    mod.loop();
    EXPECT_TRUE(mod.connected, "First Xbox controller connected");
    EXPECT_TRUE(!noWifiSleep && WiFi.sleepEnabled && g_mockWifiPs == WIFI_PS_MIN_MODEM,
                "WiFi modem sleep enabled before NimBLE init (ESP32-S3 Coex safety)");
    EXPECT_EQ(mod.batteryLevel, (uint8_t)75, "Battery level read from 0x2A19");
    EXPECT_EQ(NimBLEDevice::getClientListSize(), (size_t)1, "1 NimBLE client created");

    // 3. Simulate controller power-off disconnect (leaving client in NimBLE list)
    mod.pClient->disconnect();
    EXPECT_TRUE(!mod.connected, "Disconnected cleanly");
    EXPECT_EQ(NimBLEDevice::getClientListSize(), (size_t)1, "Stale client still in NimBLE list (MAX=1)");

    // 4. Simulate controller waking up with a ROTATED BLE MAC address (regression test for MAX_CONNECTIONS==1 bug!)
    g_mockMillis += 5000;
    NimBLEAdvertisedDevice dev2;
    dev2.name = "Xbox Wireless Controller";
    dev2.addr = NimBLEAddress("aa:bb:cc:dd:ee:02");
    dev2.rssi = -48;
    mod.targetMac = "aa:bb:cc:dd:ee:02";
    mod.onDeviceFound(&dev2);
    mod.loop();
    EXPECT_TRUE(mod.connected, "Reconnect with new MAC succeeds despite NIMBLE_MAX_CONNECTIONS == 1!");
    EXPECT_TRUE(mod.connectedMac.equalsIgnoreCase("aa:bb:cc:dd:ee:02"), "Connected to new MAC");

    // 5. Simulate failed secureConnection() -> verify single client slot is NOT leaked
    mod.pClient->disconnect();
    mod.pClient->secureShouldFail = true;
    g_mockMillis += 5000;
    mod.shouldConnect = true;
    mod.loop();
    EXPECT_TRUE(!mod.connected, "Failed secureConnection leaves connected=false");
    EXPECT_EQ(NimBLEDevice::getClientListSize(), (size_t)0, "Failed secureConnection deletes client to avoid slot leak");

    // 6. Test Forget Pad (clear_bonds) via JSON state + loop
    configNeedsWrite = false;
    JsonObject clrRoot;
    JsonObject clrXb = clrRoot.createNestedObject("xbox");
    clrXb["clear_bonds"] = true;
    mod.readFromJsonState(clrRoot);
    mod.loop();
    EXPECT_EQ(mod.targetMac.length(), (size_t)0, "clear_bonds clears saved targetMac");
    EXPECT_TRUE(NimBLEDevice::bondsDeletedCount() >= 1, "clear_bonds invokes deleteAllBonds");
    EXPECT_TRUE(configNeedsWrite, "clear_bonds schedules config write via configNeedsWrite");
  }

  static void testModeCyclingAndJsonSettings() {
    XboxBleUsermod mod;
    mod.setup();
    mod.connected = true;

    auto sendViewPress = [&]() {
      XboxBleReport r = {32768, 32768, 32768, 32768, 0, 0, 0, 0, 0x04, 0};
      mod.latestReport = r;
      mod.hasNewReport = true;
      mod.processControllerReport();
      // release
      r.buttonsHi = 0;
      mod.latestReport = r;
      mod.hasNewReport = true;
      mod.processControllerReport();
    };

    EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_WLED, "Starts in WLED mode");
    sendViewPress(); EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_SNAKE, "View 1 -> Snake");
    sendViewPress(); EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_TETRIS, "View 2 -> Tetris");
    sendViewPress(); EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_PONG, "View 3 -> Pong");
    sendViewPress(); EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_BREAKOUT, "View 4 -> Breakout");
    sendViewPress(); EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_WLED, "View 5 -> Back to WLED");

    // Verify readFromJsonState game & option toggles
    JsonObject root;
    JsonObject xb = root.createNestedObject("xbox");
    xb["game"] = "tetris";
    xb["wallWrap"] = false;
    xb["tetrisVert"] = true;
    xb["pong2p"] = true;
    mod.readFromJsonState(root);
    EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_TETRIS, "readFromJsonState switches game to Tetris");
    EXPECT_TRUE(!mod.snakeWallWrap, "readFromJsonState sets wallWrap=false");
    EXPECT_TRUE(mod.tetrisVerticalHold, "readFromJsonState sets tetrisVert=true");
    EXPECT_TRUE(mod.pongTwoPlayer, "readFromJsonState sets pong2p=true");

    JsonObject st;
    mod.addToJsonState(st);
    EXPECT_TRUE(st.containsKey("xbox"), "addToJsonState populates xbox object");
  }
};

int main() {
  std::srand(12345);
  WledArcadeTestSuite::testHidReportPacking();
  WledArcadeTestSuite::testCoordinateMapper8x32();
  WledArcadeTestSuite::testSnakeMechanics();
  WledArcadeTestSuite::testTetrisMechanics();
  WledArcadeTestSuite::testPongMechanics();
  WledArcadeTestSuite::testBreakoutMechanics();
  WledArcadeTestSuite::testScrollingMarqueeAndFont();
  WledArcadeTestSuite::testBleSingleClientReconnectAndCoex();
  WledArcadeTestSuite::testModeCyclingAndJsonSettings();

  std::cout << "========================================\n";
  std::cout << "WLED-Arcade Unit Tests: " << (g_testsRun - g_testsFailed)
            << "/" << g_testsRun << " assertions passed.\n";
  std::cout << "========================================\n";
  return g_testsFailed == 0 ? 0 : 1;
}

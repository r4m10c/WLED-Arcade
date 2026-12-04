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
    sendViewPress(); EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_FROGGER, "View 5 -> Frogger");
    sendViewPress(); EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_STARFIGHTER, "View 6 -> Starfighter");
    sendViewPress(); EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_GEODASH, "View 7 -> GeoDash");
    sendViewPress(); EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_RACER, "View 8 -> BrickRacer");
    sendViewPress(); EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_WLED, "View 9 -> Back to WLED");

    // Verify readFromJsonState game & option toggles
    JsonObject root;
    JsonObject xb = root.createNestedObject("xbox");
    xb["game"] = "frogger";
    xb["wallWrap"] = false;
    xb["tetrisVert"] = true;
    xb["pong2p"] = true;
    mod.readFromJsonState(root);
    EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_FROGGER, "readFromJsonState switches game to Frogger");
    EXPECT_TRUE(!mod.snakeWallWrap, "readFromJsonState sets wallWrap=false");
    EXPECT_TRUE(mod.tetrisVerticalHold, "readFromJsonState sets tetrisVert=true");
    EXPECT_TRUE(mod.pongTwoPlayer, "readFromJsonState sets pong2p=true");

    xb["game"] = "starfighter";
    mod.readFromJsonState(root);
    EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_STARFIGHTER, "readFromJsonState switches game to Starfighter");

    xb["game"] = "geodash";
    mod.readFromJsonState(root);
    EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_GEODASH, "readFromJsonState switches game to GeoDash");

    xb["game"] = "racer";
    mod.readFromJsonState(root);
    EXPECT_EQ(mod.activeMode, XboxBleUsermod::MODE_RACER, "readFromJsonState switches game to BrickRacer");

    JsonObject st;
    mod.addToJsonState(st);
    EXPECT_TRUE(st.containsKey("xbox"), "addToJsonState populates xbox object");
  }

  static void testFroggerMechanics() {
    XboxBleUsermod mod;
    g_mockMillis = 5000;
    mod.setup();
    mod.activeMode = XboxBleUsermod::MODE_FROGGER;
    mod.resetFroggerGame();

    EXPECT_EQ(mod.frogX, (int8_t)15, "Frog starts at x=15");
    EXPECT_EQ(mod.frogY, (int8_t)7, "Frog starts at bottom grass row y=7");
    EXPECT_EQ(mod.froggerLives, (uint8_t)3, "Frogger starts with 3 lives");
    EXPECT_EQ(mod.froggerLevel, (uint8_t)1, "Frogger starts at level 1");

    // Safe forward hop onto open road cell awards +10 points
    mod.froggerLanes[6] = 0; // clear highway lane 6
    mod.moveFrog(0, -1);
    EXPECT_EQ(mod.frogY, (int8_t)6, "Frog hops forward to y=6");
    EXPECT_EQ(mod.froggerScore, (uint16_t)10, "New furthest row awards +10 pts");
    mod.moveFrog(0, 1);  // hop back
    mod.moveFrog(0, -1); // hop forward again -> should NOT double-award +10
    EXPECT_EQ(mod.froggerScore, (uint16_t)10, "Revisiting already-reached row does not double-score");

    // Highway car collision loses a life and respawns frog
    mod.froggerLanes[5] = (1u << 15);
    mod.moveFrog(0, -1);
    EXPECT_EQ(mod.froggerLives, (uint8_t)2, "Hitting car costs 1 life");
    EXPECT_EQ(mod.frogY, (int8_t)7, "Frog respawns at y=7 after hit");

    // River log riding carries frog horizontally as lane shifts
    g_mockMillis += 1000; // clear splash timer
    mod.frogX = 10;
    mod.frogY = 3; // River lane 1 moves right (+1)
    mod.froggerLanes[3] = (0x0000001Fu << 8); // log spans x=8..12
    mod.froggerLaneLastMs[3] = g_mockMillis;
    g_mockMillis += 500;
    mod.stepFroggerGame();
    EXPECT_EQ(mod.frogX, (int8_t)11, "River log carries frog +1 right");
    EXPECT_EQ(mod.froggerLives, (uint8_t)2, "Standing on log keeps frog safe");

    // Stepping into river water costs a life
    mod.froggerLanes[2] = 0; // empty water on row 2
    mod.moveFrog(0, -1);
    EXPECT_EQ(mod.froggerLives, (uint8_t)1, "Falling in river water costs 1 life");

    // Goal Lily Pad capture & full 4-pad wave clear bonus
    g_mockMillis += 1000;
    uint16_t beforeHomeScore = mod.froggerScore;
    mod.froggerHomes[0] = true;
    mod.froggerHomes[1] = true;
    mod.froggerHomes[2] = true;
    mod.froggerHomes[3] = false;
    mod.froggerMinY = 1;
    mod.frogX = 27; // Lily pad #3 is at x=27..28
    mod.frogY = 1;
    mod.froggerLanes[1] = (1u << 27);
    mod.moveFrog(0, -1); // reaches y=0 pad #3!
    EXPECT_EQ(mod.froggerLevel, (uint8_t)2, "Filling all 4 lily pads advances to level 2");
    EXPECT_TRUE(!mod.froggerHomes[0] && !mod.froggerHomes[3], "All 4 pads reset for next level");
    EXPECT_EQ(mod.froggerScore, (uint16_t)(beforeHomeScore + 10 + 50 + 150), "4th pad awards row +50 +150 wave bonus");

    // Final life loss triggers Game Over
    mod.froggerLives = 1;
    mod.froggerLanes[6] = (1u << 15);
    mod.moveFrog(0, -1);
    EXPECT_TRUE(mod.froggerGameOver, "Losing last life triggers Frogger Game Over");
    mod.renderFroggerOverlay();
  }

  static void testStarfighterMechanics() {
    XboxBleUsermod mod;
    g_mockMillis = 8000;
    mod.setup();
    mod.activeMode = XboxBleUsermod::MODE_STARFIGHTER;
    mod.resetStarfighterGame();

    EXPECT_EQ(mod.sfShipX, (int8_t)2, "Starfighter starts at x=2");
    EXPECT_EQ(mod.sfShipY, (int8_t)3, "Starfighter starts at y=3");
    EXPECT_EQ(mod.sfLives, (uint8_t)3, "Starfighter starts with 3 shields");
    EXPECT_EQ(mod.sfBombs, (uint8_t)1, "Starfighter starts with 1 EMP bomb");

    // Laser firing + fire rate cooldown
    EXPECT_TRUE(mod.fireStarfighterLaser(), "First laser shot fires");
    EXPECT_TRUE(!mod.fireStarfighterLaser(), "Rapid duplicate shot within 150ms is throttled");
    g_mockMillis += 200;
    EXPECT_TRUE(mod.fireStarfighterLaser(), "Laser fires again after cooldown");

    // Laser destroys 1-HP Scout enemy
    mod.resetStarfighterGame();
    g_mockMillis = 9000;
    mod.sfBullets[0] = { true, 10.0f, 3 };
    mod.sfEnemies[0] = { true, 10.5f, 3.0f, -0.3f, 0.0f, 1, 0, 0 };
    mod.lastSfSpawnMs = g_mockMillis;
    mod.stepStarfighterGame();
    EXPECT_TRUE(!mod.sfEnemies[0].active, "Laser destroys 1-HP Scout");
    EXPECT_TRUE(!mod.sfBullets[0].active, "Laser is consumed on impact");
    EXPECT_EQ(mod.sfScore, (uint16_t)10, "Scout kill awards 10 pts");
    EXPECT_EQ(mod.sfKills, (uint16_t)1, "Kill counter increments");

    // 2-HP Armored Cruiser takes 2 hits (flashes on hit 1, dies on hit 2 for +25 pts)
    mod.sfBullets[0] = { true, 15.0f, 4 };
    mod.sfEnemies[0] = { true, 15.5f, 4.0f, -0.2f, 0.0f, 2, 2, 0 };
    mod.stepStarfighterGame();
    EXPECT_TRUE(mod.sfEnemies[0].active, "Cruiser survives 1st hit");
    EXPECT_EQ(mod.sfEnemies[0].hp, (uint8_t)1, "Cruiser drops from 2 HP to 1 HP");
    EXPECT_TRUE(mod.sfEnemies[0].hitFlash > 0, "Cruiser flashes white on armor hit");
    mod.sfBullets[0] = { true, 14.5f, 4 };
    mod.stepStarfighterGame();
    EXPECT_TRUE(!mod.sfEnemies[0].active, "Cruiser destroyed on 2nd hit");
    EXPECT_EQ(mod.sfScore, (uint16_t)35, "Cruiser kill awards 25 pts (total 35)");

    // Overdrive EMP Bomb wipes all enemies on screen and consumes 1 bomb
    mod.sfEnemies[0] = { true, 20.0f, 1.0f, -0.3f, 0.0f, 1, 0, 0 };
    mod.sfEnemies[1] = { true, 25.0f, 6.0f, -0.3f, 0.0f, 2, 2, 0 };
    EXPECT_TRUE(mod.triggerStarfighterBomb(), "EMP bomb fires when sfBombs > 0");
    EXPECT_EQ(mod.sfBombs, (uint8_t)0, "EMP bomb count decrements to 0");
    EXPECT_TRUE(!mod.sfEnemies[0].active && !mod.sfEnemies[1].active, "EMP bomb clears all active enemies");
    EXPECT_EQ(mod.sfScore, (uint16_t)55, "EMP bomb awards +10 pts per vaporized enemy");
    EXPECT_TRUE(!mod.triggerStarfighterBomb(), "Cannot trigger EMP bomb with 0 bombs");

    // Ship collision drops 1 shield and grants 1.4s invulnerability
    mod.sfEnemies[0] = { true, 2.2f, 3.0f, -0.4f, 0.0f, 1, 0, 0 };
    mod.stepStarfighterGame();
    EXPECT_EQ(mod.sfLives, (uint8_t)2, "Enemy collision costs 1 shield");
    // Immediate second hit during invulnerability must NOT drop another shield
    mod.sfEnemies[0] = { true, 2.2f, 3.0f, -0.4f, 0.0f, 1, 0, 0 };
    mod.stepStarfighterGame();
    EXPECT_EQ(mod.sfLives, (uint8_t)2, "Invulnerability shield prevents instant back-to-back damage");

    // Final shield loss after invulnerability ends -> Game Over
    mod.sfLives = 1;
    g_mockMillis += 2000;
    mod.sfEnemies[0] = { true, 2.2f, 3.0f, -0.4f, 0.0f, 1, 0, 0 };
    mod.stepStarfighterGame();
    EXPECT_TRUE(mod.sfGameOver, "Losing last shield triggers Starfighter Game Over");
    mod.renderStarfighterOverlay();
  }

  static void testGeoDashMechanics() {
    XboxBleUsermod mod;
    g_mockMillis = 12000;
    mod.setup();
    mod.activeMode = XboxBleUsermod::MODE_GEODASH;
    mod.resetGeoDashGame();

    EXPECT_TRUE(mod.dashOnGround, "GeoDash starts on ground");
    EXPECT_EQ((int)mod.dashY, 6, "GeoDash starts standing at y=6 above floor row 7");
    EXPECT_EQ(mod.dashScore, (uint16_t)0, "GeoDash starts score 0");

    // Procedural generator produces diverse obstacles (platforms, spikes) over 80 cols
    bool sawPlatform = false, sawSpike = false;
    for (int i = 0; i < 80; i++) {
      uint8_t sol = 0, spk = 0;
      mod.generateNextDashCol(sol, spk);
      if (sol & ((1u << 5) | (1u << 4) | (1u << 3))) sawPlatform = true;
      if (spk != 0) sawSpike = true;
    }
    EXPECT_TRUE(sawPlatform, "Procedural level generator creates elevated platforms");
    EXPECT_TRUE(sawSpike, "Procedural level generator creates spike obstacles");

    // Jump & land onto an elevated platform (y=5) -> MUST trigger a propagating ripple!
    mod.resetGeoDashGame();
    for (uint8_t x = 0; x < 32; x++) {
      mod.dashSolid[x] = (1u << 7) | (1u << 5); // Continuous platform at y=5 for controlled landing test
      mod.dashSpike[x] = 0;
    }
    // Start airborne directly above platform y=5 falling down onto it
    mod.dashY = 3.6f;
    mod.dashVY = 0.5f;
    mod.dashOnGround = false;
    mod.stepGeoDashGame();
    EXPECT_TRUE(mod.dashOnGround, "Falling player lands cleanly on elevated platform y=5");
    EXPECT_EQ((int)mod.dashY, 4, "Player rests at y=4 on top of platform y=5");
    EXPECT_TRUE(mod.dashRipples[0].active, "Landing on platform spawns an active ripple wave");
    EXPECT_EQ(mod.dashRipples[0].surfaceY, (int8_t)5, "Ripple propagates on the landed platform surface row (y=5)");

    // Step again -> ripple expands along the landed platform ONLY (does NOT bleed into background sky!)
    float r0 = mod.dashRipples[0].radius;
    mod.stepGeoDashGame();
    EXPECT_TRUE(mod.dashRipples[0].radius > r0, "Ripple wave expands outward over subsequent ticks");
    mod.dashRipples[0].originX = 5.0f;
    mod.dashRipples[0].surfaceY = 5;
    mod.dashRipples[0].radius = 3.0f;
    mod.dashLevel = 1;
    mod.renderGeoDashOverlay();
    uint32_t platAtRipple = strip.fb[5][8];  // x=8 on y=5 is dist 3.0 -> right on the platform ripple!
    uint32_t platFar      = strip.fb[5][25]; // distant unrippled platform pixel on y=5
    uint32_t skyAbove     = strip.fb[2][5];  // sky pixel above ripple must stay pure background color
    uint32_t skyFar       = strip.fb[0][28];
    EXPECT_TRUE(platAtRipple != platFar, "Landing ripple brightens pixels along the landed platform");
    EXPECT_EQ(skyAbove, skyFar, "Platform ripple does NOT bleed onto background sky pixels");

    // Long-press jump reaches significantly higher than a quick tap jump!
    mod.resetGeoDashGame();
    for (uint8_t x = 0; x < 32; x++) { mod.dashSolid[x] = (1u << 7); mod.dashSpike[x] = 0; }
    mod.dashJumpHeld = false;
    mod.triggerGeoDashJump();
    float tapPeakY = 6.0f;
    for (int t = 0; t < 10; t++) {
      mod.stepGeoDashGame();
      if (mod.dashY < tapPeakY) tapPeakY = mod.dashY;
    }

    mod.resetGeoDashGame();
    for (uint8_t x = 0; x < 32; x++) { mod.dashSolid[x] = (1u << 7); mod.dashSpike[x] = 0; }
    mod.dashJumpHeld = true;
    mod.triggerGeoDashJump();
    float holdPeakY = 6.0f;
    for (int t = 0; t < 10; t++) {
      mod.stepGeoDashGame();
      if (mod.dashY < holdPeakY) holdPeakY = mod.dashY;
    }
    EXPECT_TRUE(holdPeakY < (tapPeakY - 1.5f), "Long-press jump rises substantially higher than a short tap jump");

    // Different levels change background theme color
    mod.dashRipples[0].active = false;
    mod.dashLevel = 1;
    mod.renderGeoDashOverlay();
    uint32_t bgLv1 = strip.fb[0][28];
    mod.dashLevel = 2;
    mod.renderGeoDashOverlay();
    uint32_t bgLv2 = strip.fb[0][28];
    EXPECT_TRUE(bgLv1 != bgLv2, "Level 2 uses a different background color theme than Level 1");

    // Verify NO boost/trail pixel behind airborne player cube
    mod.dashOnGround = false;
    mod.dashY = 2.0f;
    mod.renderGeoDashOverlay();
    EXPECT_EQ(strip.fb[2][XboxBleUsermod::DASH_PLAYER_X - 1], bgLv2, "Airborne cube has no boost/trail pixel behind it");

    // Spike collision triggers Game Over
    mod.resetGeoDashGame();
    for (uint8_t x = 0; x < 32; x++) { mod.dashSolid[x] = (1u << 7); mod.dashSpike[x] = 0; }
    mod.dashSpike[XboxBleUsermod::DASH_PLAYER_X] = (1u << 6);
    mod.dashScrollAccum = 0.0f;
    mod.dashSpeed = 0.0f;
    mod.stepGeoDashGame();
    EXPECT_TRUE(mod.dashGameOver, "Hitting a spike triggers GeoDash Game Over");

    // Falling into a floor pit triggers Game Over
    mod.resetGeoDashGame();
    for (uint8_t x = 0; x < 32; x++) { mod.dashSolid[x] = 0; mod.dashSpike[x] = 0; }
    mod.dashY = 6.2f;
    mod.dashVY = 0.6f;
    mod.dashOnGround = false;
    mod.stepGeoDashGame();
    EXPECT_TRUE(mod.dashGameOver, "Falling into a pit triggers GeoDash Game Over");
  }

  static void testBrickRacerMechanics() {
    XboxBleUsermod mod;
    g_mockMillis = 15000;
    mod.setup();
    mod.activeMode = XboxBleUsermod::MODE_RACER;
    mod.resetBrickRacerGame();

    EXPECT_EQ(mod.racerLane, (uint8_t)0, "Brick Racer starts in lane 0");
    EXPECT_EQ(mod.racerSpeedLevel, (uint8_t)1, "Brick Racer starts at speed level 1");
    EXPECT_TRUE(!mod.racerGameOver, "Brick Racer starts alive");

    // Turbo mode halves the step interval
    mod.racerTurbo = false;
    uint16_t normalMs = mod.racerStepIntervalMs();
    mod.racerTurbo = true;
    uint16_t turboMs = mod.racerStepIntervalMs();
    EXPECT_TRUE(turboMs < normalMs, "Holding Turbo accelerates Brick Racer step rate");

    // Overtaking a rival car in the other lane awards points (+20 in turbo, +10 normal)
    mod.racerLane = 0;
    mod.racerCars[0] = { true, -1, 1, 0, false }; // next step x=-2 => x+3=1 < RACER_PLAYER_X(2) -> overtaken!
    mod.stepBrickRacerGame();
    EXPECT_EQ(mod.racerPassed, (uint16_t)1, "Overtaken car increments passed counter");
    EXPECT_EQ(mod.racerScore, (uint16_t)20, "Turbo overtake awards +20 pts");

    // Render check: player car draws 7 distinct pixels in lane 0 (y=1..3) + dashed borders on y=0 and y=7
    mod.racerCars[0].active = false;
    for (uint8_t i = 0; i < XboxBleUsermod::MAX_RACER_CARS; i++) mod.racerCars[i].active = false;
    mod.racerTurbo = false;
    mod.renderBrickRacerOverlay();
    int carPixels = 0;
    for (int x = 2; x <= 5; x++) {
      for (int y = 1; y <= 3; y++) {
        if (strip.fb[y][x] != 0) carPixels++;
      }
    }
    EXPECT_EQ(carPixels, 7, "Classic 4x3 Brick Game car sprite renders exactly 7 pixels");

    // Switching lanes directly into an adjacent rival car triggers immediate crash
    mod.resetBrickRacerGame();
    mod.racerLane = 0;
    mod.racerCars[0] = { true, 3, 1, 0, false }; // rival directly alongside player in lane 1
    XboxBleReport rep = {32768, 32768, 32768, 32768, 0, 0, 5, 0, 0, 0}; // D-Pad Down -> lane 1
    mod.processBrickRacerInput(rep, 0, 0);
    EXPECT_EQ(mod.racerLane, (uint8_t)1, "D-Pad Down switches player car to bottom lane");
    EXPECT_TRUE(mod.racerGameOver, "Swerving into rival car triggers immediate Brick Racer crash");
  }

  static void testHighScorePersistenceAndReset() {
    XboxBleUsermod mod;
    g_mockMillis = 20000;
    mod.setup();

    // 1. Pong win streak tracks pongHighScore on Left wins and resets streak on loss
    mod.activeMode = XboxBleUsermod::MODE_PONG;
    mod.resetPongGame();
    mod.pongScoreLeft = 6;
    mod.pongBallX = 31.8f;
    mod.pongBallVX = 0.65f;
    mod.stepPongGame();
    EXPECT_EQ(mod.pongWinStreak, (uint16_t)1, "Pong Left victory increments win streak to 1");
    EXPECT_EQ(mod.pongHighScore, (uint16_t)1, "Pong high score records best win streak");
    mod.resetPongGame();
    mod.pongScoreLeft = 6;
    mod.pongBallX = 31.8f;
    mod.pongBallVX = 0.65f;
    mod.stepPongGame();
    EXPECT_EQ(mod.pongHighScore, (uint16_t)2, "Consecutive Pong win updates best streak to 2");
    mod.resetPongGame();
    mod.pongScoreRight = 6;
    mod.pongBallX = 0.1f;
    mod.pongBallVX = -0.65f;
    mod.stepPongGame();
    EXPECT_EQ(mod.pongWinStreak, (uint16_t)0, "Pong loss resets active win streak");
    EXPECT_EQ(mod.pongHighScore, (uint16_t)2, "Pong loss preserves all-time best streak");

    // 2. Flash-wear safety: setting a new high score marks highScoreDirty without spamming configNeedsWrite mid-game,
    //    then flushes configNeedsWrite ONCE when the game ends in loop().
    configNeedsWrite = false;
    mod.activeMode = XboxBleUsermod::MODE_SNAKE;
    mod.resetSnakeGame();
    mod.foodPos = { (int8_t)(mod.snakeBody[0].x + 1), mod.snakeBody[0].y };
    mod.stepSnakeGame();
    EXPECT_TRUE(mod.highScoreDirty, "New record marks highScoreDirty=true");
    EXPECT_TRUE(mod.newRecordThisRun, "New record sets newRecordThisRun=true");
    EXPECT_TRUE(!configNeedsWrite, "Mid-game scoring does not immediately trigger flash write");
    mod.snakeGameOver = true;
    mod.loop();
    EXPECT_TRUE(configNeedsWrite, "Game Over flushes dirty high score to WLED config");
    EXPECT_TRUE(!mod.highScoreDirty, "highScoreDirty clears after flush");

    // 3. All 8 high scores round-trip through WLED config (addToConfig -> readFromConfig)
    mod.snakeHighScore = 42;
    mod.tetrisHighScore = 310;
    mod.pongHighScore = 5;
    mod.breakoutHighScore = 240;
    mod.froggerHighScore = 480;
    mod.sfHighScore = 620;
    mod.dashHighScore = 195;
    mod.racerHighScore = 370;

    JsonObject cfgRoot;
    mod.addToConfig(cfgRoot);

    XboxBleUsermod restored;
    restored.setup();
    EXPECT_TRUE(restored.readFromConfig(cfgRoot), "readFromConfig succeeds");
    EXPECT_EQ(restored.snakeHighScore, (uint16_t)42, "Restored Snake high score");
    EXPECT_EQ(restored.tetrisHighScore, (uint16_t)310, "Restored Tetris high score");
    EXPECT_EQ(restored.pongHighScore, (uint16_t)5, "Restored Pong high score");
    EXPECT_EQ(restored.breakoutHighScore, (uint16_t)240, "Restored Breakout high score");
    EXPECT_EQ(restored.froggerHighScore, (uint16_t)480, "Restored Frogger high score");
    EXPECT_EQ(restored.sfHighScore, (uint16_t)620, "Restored Starfighter high score");
    EXPECT_EQ(restored.dashHighScore, (uint16_t)195, "Restored GeoDash high score");
    EXPECT_EQ(restored.racerHighScore, (uint16_t)370, "Restored BrickRacer high score");

    // 4. JSON resetHighs clears all 8 high scores and marks configNeedsWrite
    configNeedsWrite = false;
    JsonObject rstRoot;
    JsonObject rstXb = rstRoot.createNestedObject("xbox");
    rstXb["resetHighs"] = true;
    restored.readFromJsonState(rstRoot);
    EXPECT_EQ(restored.snakeHighScore, (uint16_t)0, "resetHighs clears Snake high");
    EXPECT_EQ(restored.tetrisHighScore, (uint16_t)0, "resetHighs clears Tetris high");
    EXPECT_EQ(restored.pongHighScore, (uint16_t)0, "resetHighs clears Pong high");
    EXPECT_EQ(restored.breakoutHighScore, (uint16_t)0, "resetHighs clears Breakout high");
    EXPECT_EQ(restored.froggerHighScore, (uint16_t)0, "resetHighs clears Frogger high");
    EXPECT_EQ(restored.sfHighScore, (uint16_t)0, "resetHighs clears Starfighter high");
    EXPECT_EQ(restored.dashHighScore, (uint16_t)0, "resetHighs clears GeoDash high");
    EXPECT_EQ(restored.racerHighScore, (uint16_t)0, "resetHighs clears BrickRacer high");
    EXPECT_TRUE(configNeedsWrite, "resetHighs schedules config save");
  }

  static void testXboxBleRumbleAndGameHaptics() {
    NimBLEDevice::resetMock();
    g_mockMillis = 30000;

    // 1. Verify exact 8-byte Xbox BLE HID Output Report (Report ID 0x03) packing & >100 clamping
    XboxBleUsermod::XboxRumbleCmd cmd = {120, 45, 30, 80, 14, 6, 1, 2};
    uint8_t pkt[8] = {0};
    XboxBleUsermod::buildXboxRumblePacket(cmd, pkt);
    EXPECT_EQ(pkt[0], (uint8_t)0x0F, "Enable mask activates all 4 actuators (weak|strong|rt|lt)");
    EXPECT_EQ(pkt[1], (uint8_t)30,   "Byte 1 = Left Trigger magnitude");
    EXPECT_EQ(pkt[2], (uint8_t)80,   "Byte 2 = Right Trigger magnitude");
    EXPECT_EQ(pkt[3], (uint8_t)100,  "Byte 3 = Strong motor clamped to 100");
    EXPECT_EQ(pkt[4], (uint8_t)45,   "Byte 4 = Weak motor magnitude");
    EXPECT_EQ(pkt[5], (uint8_t)14,   "Byte 5 = Duration (10ms units)");
    EXPECT_EQ(pkt[6], (uint8_t)6,    "Byte 6 = Delay (10ms units)");
    EXPECT_EQ(pkt[7], (uint8_t)1,    "Byte 7 = Loop count");

    // 2. Connect mock Xbox controller -> auto-discovers Output Report 0x03 (2908 == {0x03,0x02}) & sends welcome rumble
    XboxBleUsermod mod;
    mod.setup();
    NimBLEAdvertisedDevice dev;
    dev.name = "Xbox Wireless Controller";
    dev.addr = NimBLEAddress("aa:bb:cc:dd:ee:99");
    mod.targetMac = "aa:bb:cc:dd:ee:99";
    mod.onDeviceFound(&dev);
    mod.loop();
    EXPECT_TRUE(mod.connected, "Controller connected for rumble tests");
    EXPECT_TRUE(mod.pRumbleChar != nullptr, "Discovered Xbox BLE HID Output Report 0x03 rumble characteristic");
    // Flush queued welcome double-pulse via loop()
    g_mockMillis += 100;
    mod.loop();
    EXPECT_EQ(mod.pClient->rumbleChar.writeCount, 1, "Welcome rumble sent once via Write Without Response");
    EXPECT_TRUE(!mod.pClient->rumbleChar.lastWriteNeedResp, "Rumble uses non-blocking Write Without Response");
    EXPECT_EQ(mod.pClient->rumbleChar.lastWritten.size(), (size_t)8, "Rumble payload is exactly 8 bytes");
    EXPECT_EQ(mod.pClient->rumbleChar.lastWritten[7], (uint8_t)1, "Welcome rumble is a double-pulse");

    // 3. Snake: eating regular apple triggers crisp weak buzz; Golden Power-Up triggers stronger double-pulse
    mod.activeMode = XboxBleUsermod::MODE_SNAKE;
    mod.resetSnakeGame();
    mod.foodPos = { (int8_t)(mod.snakeBody[0].x + 1), mod.snakeBody[0].y };
    mod.stepSnakeGame();
    g_mockMillis += 100;
    EXPECT_TRUE(mod.flushPendingRumble(), "Snake apple bite triggers rumble");
    EXPECT_EQ(mod.pClient->rumbleChar.lastWritten[0], (uint8_t)0x01, "Apple bite uses weak motor only");
    EXPECT_EQ(mod.pClient->rumbleChar.lastWritten[4], (uint8_t)45,   "Apple bite weak power = 45");

    mod.snakePowerUpActive = true;
    mod.snakePowerUpBonus = 3;
    mod.snakePowerUpSpawnMs = g_mockMillis;
    mod.snakePowerUpPos = { (int8_t)(mod.snakeBody[0].x + 1), mod.snakeBody[0].y };
    mod.foodPos = { 0, 0 };
    mod.stepSnakeGame();
    g_mockMillis += 100;
    EXPECT_TRUE(mod.flushPendingRumble(), "Snake Golden Power-Up triggers rumble");
    EXPECT_EQ(mod.pClient->rumbleChar.lastWritten[0], (uint8_t)0x0F, "Golden Power-Up engages all 4 motors");
    EXPECT_EQ(mod.pClient->rumbleChar.lastWritten[7], (uint8_t)1,    "Golden Power-Up double-pulses");

    // 4. Tetris: 4-line TETRIS triggers triple-pulse celebration
    mod.activeMode = XboxBleUsermod::MODE_TETRIS;
    mod.resetTetrisGame();
    memset(mod.tetrisBoard, 0, sizeof(mod.tetrisBoard));
    for (int r = 28; r < 32; r++) {
      for (int c = 0; c < 8; c++) if (c != 2) mod.tetrisBoard[r][c] = 1;
    }
    mod.curPieceType = 0; // vertical I piece (rot 1 mask 0x2222 occupies col c=2 across 4 rows)
    mod.curRotation = 1;
    mod.curPieceX = 0;
    mod.curPieceY = 28;
    mod.lockTetrisPieceAndClearLines();
    g_mockMillis += 100;
    EXPECT_TRUE(mod.flushPendingRumble(), "4-line Tetris triggers rumble");
    EXPECT_EQ(mod.pClient->rumbleChar.lastWritten[7], (uint8_t)2, "4-line Tetris sends triple-pulse celebration");

    // 5. Starfighter: laser triggers RT impulse trigger kick; EMP Bomb overrides with massive full-motor shockwave
    mod.activeMode = XboxBleUsermod::MODE_STARFIGHTER;
    mod.resetStarfighterGame();
    mod.fireStarfighterLaser();
    g_mockMillis += 100;
    EXPECT_TRUE(mod.flushPendingRumble(), "Starfighter laser triggers RT impulse rumble");
    EXPECT_TRUE((mod.pClient->rumbleChar.lastWritten[0] & 0x04) != 0, "Laser activates Right Trigger actuator");
    EXPECT_EQ(mod.pClient->rumbleChar.lastWritten[2], (uint8_t)40, "Laser RT recoil magnitude = 40");

    // Priority override: queue subtle rumble then EMP bomb in same tick -> EMP bomb wins!
    mod.queueRumble(10, 10, 4, 0, 0, 0, 0, 1);
    mod.triggerStarfighterBomb();
    EXPECT_TRUE(mod.flushPendingRumble(), "High-priority EMP bomb bypasses throttle and overrides weak rumble");
    EXPECT_EQ(mod.pClient->rumbleChar.lastWritten[3], (uint8_t)100, "EMP bomb fires 100% strong motor");
    EXPECT_EQ(mod.pClient->rumbleChar.lastWritten[1], (uint8_t)80,  "EMP bomb fires 80% LT impulse trigger");

    // 6. Geo Dash: platform landing triggers tactile landing rumble synced with ripple
    mod.activeMode = XboxBleUsermod::MODE_GEODASH;
    mod.resetGeoDashGame();
    for (uint8_t x = 0; x < 32; x++) { mod.dashSolid[x] = (1u << 7) | (1u << 5); mod.dashSpike[x] = 0; }
    mod.dashY = 3.6f; mod.dashVY = 0.5f; mod.dashOnGround = false;
    mod.stepGeoDashGame();
    g_mockMillis += 100;
    EXPECT_TRUE(mod.flushPendingRumble(), "Geo Dash platform landing triggers rumble alongside ripple");
    EXPECT_EQ(mod.pClient->rumbleChar.lastWritten[3], (uint8_t)30, "Geo Dash landing thump strong = 30");

    // 7. Brick Racer: Nitro overtake triggers stronger rumble + RT rev
    mod.activeMode = XboxBleUsermod::MODE_RACER;
    mod.resetBrickRacerGame();
    mod.racerTurbo = true;
    mod.racerCars[0] = { true, -1, 1, 0, false };
    mod.stepBrickRacerGame();
    g_mockMillis += 100;
    EXPECT_TRUE(mod.flushPendingRumble(), "Brick Racer Nitro overtake triggers rumble");
    EXPECT_EQ(mod.pClient->rumbleChar.lastWritten[2], (uint8_t)45, "Nitro overtake engages RT rev = 45");

    // 8. Disabling rumble silences all haptic events & persists in config; testRumble works when enabled
    JsonObject rRoot;
    JsonObject rXb = rRoot.createNestedObject("xbox");
    rXb["rumble"] = false;
    mod.readFromJsonState(rRoot);
    EXPECT_TRUE(!mod.rumbleEnabled, "JSON rumble=false disables haptics");
    int countBefore = mod.pClient->rumbleChar.writeCount;
    mod.queueRumble(90, 90, 20, 0, 0, 0, 0, 3);
    g_mockMillis += 100;
    EXPECT_TRUE(!mod.flushPendingRumble(), "Disabled rumble sends nothing");
    EXPECT_EQ(mod.pClient->rumbleChar.writeCount, countBefore, "Zero BLE writes while rumble disabled");

    JsonObject cfgOut;
    mod.addToConfig(cfgOut);
    XboxBleUsermod reloaded;
    reloaded.setup();
    reloaded.readFromConfig(cfgOut);
    EXPECT_TRUE(!reloaded.rumbleEnabled, "rumbleEnabled=false round-trips through WLED config");

    rXb["rumble"] = true;
    rXb["testRumble"] = true;
    mod.readFromJsonState(rRoot);
    g_mockMillis += 100;
    EXPECT_TRUE(mod.flushPendingRumble(), "JSON testRumble fires haptic test pulse");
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
  WledArcadeTestSuite::testFroggerMechanics();
  WledArcadeTestSuite::testStarfighterMechanics();
  WledArcadeTestSuite::testGeoDashMechanics();
  WledArcadeTestSuite::testBrickRacerMechanics();
  WledArcadeTestSuite::testHighScorePersistenceAndReset();
  WledArcadeTestSuite::testXboxBleRumbleAndGameHaptics();
  WledArcadeTestSuite::testScrollingMarqueeAndFont();
  WledArcadeTestSuite::testBleSingleClientReconnectAndCoex();
  WledArcadeTestSuite::testModeCyclingAndJsonSettings();

  std::cout << "========================================\n";
  std::cout << "WLED-Arcade Unit Tests: " << (g_testsRun - g_testsFailed)
            << "/" << g_testsRun << " assertions passed.\n";
  std::cout << "========================================\n";
  return g_testsFailed == 0 ? 0 : 1;
}

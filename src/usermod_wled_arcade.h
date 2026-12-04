#pragma once

#include "wled.h"
#include <NimBLEDevice.h>

// HID Over GATT (HOGP) UUIDs used by Xbox Wireless Controllers (BLE)
static NimBLEUUID SERVICE_HID_UUID("1812");
static NimBLEUUID CHAR_REPORT_UUID("2A4D");
static NimBLEUUID DESC_REPORT_REF_UUID("2908");
static NimBLEUUID SERVICE_BATTERY_UUID("180F");
static NimBLEUUID CHAR_BATTERY_UUID("2A19");

/**
 * Xbox BLE HID Input Report (16 bytes for Xbox Series X|S & Xbox One BLE firmware)
 * Byte 0..1   : Left Stick X  (uint16, 0..65535, center ~32768)
 * Byte 2..3   : Left Stick Y  (uint16, 0..65535, center ~32768)
 * Byte 4..5   : Right Stick X (uint16, 0..65535, center ~32768)
 * Byte 6..7   : Right Stick Y (uint16, 0..65535, center ~32768)
 * Byte 8..9   : Left Trigger  (uint16, 0..1023)
 * Byte 10..11 : Right Trigger (uint16, 0..1023)
 * Byte 12     : D-Pad Hat     (0=none, 1=N, 2=NE, 3=E, 4=SE, 5=S, 6=SW, 7=W, 8=NW)
 * Byte 13     : Buttons Lo    (Bit0=A, Bit1=B, Bit3=X, Bit4=Y, Bit6=LB, Bit7=RB)
 * Byte 14     : Buttons Hi    (Bit2=View/Back, Bit3=Menu/Start, Bit4=Xbox, Bit5=LS, Bit6=RS)
 * Byte 15     : Share button  (Bit0=Share)
 */
struct __attribute__((packed)) XboxBleReport {
  uint16_t lx;
  uint16_t ly;
  uint16_t rx;
  uint16_t ry;
  uint16_t lt;
  uint16_t rt;
  uint8_t  dpad;
  uint8_t  buttonsLo;
  uint8_t  buttonsHi;
  uint8_t  share;
};

// 7 Standard Tetrominoes x 4 Rotations (4x4 bitmasks, bit 15 = top-left (0,0))
static const uint16_t TETROMINO_SHAPES[7][4] = {
  {0x0F00, 0x2222, 0x00F0, 0x4444}, // 0: I (Cyan)
  {0x6600, 0x6600, 0x6600, 0x6600}, // 1: O (Yellow)
  {0x0E40, 0x4C40, 0x4E00, 0x4640}, // 2: T (Purple)
  {0x06C0, 0x8C40, 0x6C00, 0x4620}, // 3: S (Green)
  {0x0C60, 0x4C80, 0xC600, 0x2640}, // 4: Z (Red)
  {0x0E20, 0x44C0, 0x8E00, 0x6440}, // 5: J (Blue)
  {0x0E80, 0xC440, 0x2E00, 0x4460}  // 6: L (Orange)
};

static const uint32_t TETROMINO_COLORS[8] = {
  0,                         // 0: Empty
  RGBW32(0, 240, 255, 0),    // 1: I - Cyan
  RGBW32(255, 220, 0, 0),    // 2: O - Yellow
  RGBW32(180, 0, 255, 0),    // 3: T - Purple
  RGBW32(0, 235, 60, 0),     // 4: S - Green
  RGBW32(255, 20, 40, 0),    // 5: Z - Red
  RGBW32(20, 70, 255, 0),    // 6: J - Blue
  RGBW32(255, 120, 0, 0)     // 7: L - Orange
};

class XboxBleUsermod;
static XboxBleUsermod* g_xboxUsermod = nullptr;

class XboxBleUsermod : public Usermod {
#ifdef WLED_ARCADE_UNIT_TEST
  friend class WledArcadeTestSuite;
#endif
private:
  bool enabled = true;
  bool bleInitialized = false;
  bool pendingScanRequest = false;
  bool pendingClearList = false;
  bool pendingClearBonds = false;
  bool pendingDisconnect = false;
  bool pendingConnectByMac = false;
  String pendingConnectMac = "";
  bool autoConnectSaved = true;
  bool autoConnectAny = false;
  volatile bool connected = false;
  volatile bool shouldConnect = false;
  volatile bool isConnecting = false;
  volatile bool isScanning = false;

  uint32_t scanDurationSec = 6;
  uint32_t lastScanAttemptMs = 0;
  uint32_t lastConnectAttemptMs = 0;
  uint32_t lastInputApplyMs = 0;
  uint32_t scanIntervalMs = 25000;
  uint16_t deadzone = 6500;

  String targetMac = "";
  String connectedName = "";
  String connectedMac = "";
  uint8_t batteryLevel = 0;

  NimBLEAdvertisedDevice* targetDevice = nullptr;
  NimBLEClient* pClient = nullptr;
  NimBLERemoteCharacteristic* pRumbleChar = nullptr;

  // Xbox BLE HID Haptic Rumble (Output Report ID 0x03 -> 8-byte GATT payload on 0x2A4D)
  struct XboxRumbleCmd {
    uint8_t strong;       // Left main heavy motor (0..100)
    uint8_t weak;         // Right main high-freq motor (0..100)
    uint8_t lt;           // Left impulse trigger (0..100)
    uint8_t rt;           // Right impulse trigger (0..100)
    uint8_t duration10ms; // Active pulse duration in 10ms increments
    uint8_t delay10ms;    // Pause between repeated pulses in 10ms increments
    uint8_t loops;        // Extra repeats (0 = single pulse, 1 = double pulse)
    uint8_t priority;     // 1 = subtle, 2 = medium/reward, 3 = impact/game over
  };

  bool rumbleEnabled = true;
  bool hasPendingRumble = false;
  XboxRumbleCmd pendingRumble = {0, 0, 0, 0, 0, 0, 0, 0};
  uint32_t lastRumbleSendMs = 0;

  static void buildXboxRumblePacket(const XboxRumbleCmd& cmd, uint8_t out[8]) {
    uint8_t lt     = (cmd.lt > 100) ? 100 : cmd.lt;
    uint8_t rt     = (cmd.rt > 100) ? 100 : cmd.rt;
    uint8_t strong = (cmd.strong > 100) ? 100 : cmd.strong;
    uint8_t weak   = (cmd.weak > 100) ? 100 : cmd.weak;

    uint8_t enable = 0;
    if (weak > 0)   enable |= 0x01; // Bit 0: Right weak motor
    if (strong > 0) enable |= 0x02; // Bit 1: Left strong motor
    if (rt > 0)     enable |= 0x04; // Bit 2: Right impulse trigger
    if (lt > 0)     enable |= 0x08; // Bit 3: Left impulse trigger

    out[0] = enable;
    out[1] = lt;
    out[2] = rt;
    out[3] = strong;
    out[4] = weak;
    out[5] = cmd.duration10ms;
    out[6] = cmd.delay10ms;
    out[7] = cmd.loops;
  }

  void queueRumble(uint8_t strong, uint8_t weak, uint8_t duration10ms,
                   uint8_t lt = 0, uint8_t rt = 0, uint8_t delay10ms = 0,
                   uint8_t loops = 0, uint8_t priority = 1) {
    if (!rumbleEnabled || !connected) return;
    if (!hasPendingRumble || priority >= pendingRumble.priority) {
      pendingRumble = { strong, weak, lt, rt, duration10ms, delay10ms, loops, priority };
      hasPendingRumble = true;
    }
  }

  bool flushPendingRumble() {
    if (!hasPendingRumble) return false;
    if (!rumbleEnabled || !connected || !pRumbleChar || isConnecting) {
      if (!rumbleEnabled || !connected) hasPendingRumble = false;
      return false;
    }
    uint32_t now = millis();
    // Avoid flooding BLE ATT TX queue on rapid events unless high-priority impact
    if (pendingRumble.priority < 3 && lastRumbleSendMs != 0 && (now - lastRumbleSendMs < 35)) {
      return false;
    }
    uint8_t pkt[8];
    buildXboxRumblePacket(pendingRumble, pkt);
    hasPendingRumble = false;
    lastRumbleSendMs = now;
    bool needResp = !pRumbleChar->canWriteNoResponse();
    return pRumbleChar->writeValue(pkt, sizeof(pkt), needResp);
  }

  volatile bool hasNewReport = false;
  XboxBleReport latestReport = {32768, 32768, 32768, 32768, 0, 0, 0, 0, 0, 0};
  XboxBleReport prevReport   = {32768, 32768, 32768, 32768, 0, 0, 0, 0, 0, 0};

  struct ScannedPad {
    String name;
    String address;
    int rssi;
    NimBLEAdvertisedDevice advCopy;
    bool hasAdv = false;
  };
  std::vector<ScannedPad> discoveredPads;

  // =========================================================================
  // 8x32 Matrix Arcade Engine: Mode Selection
  // (0: WLED | 1: Snake | 2: Tetris | 3: Pong | 4: Breakout | 5: Frogger | 6: Starfighter | 7: GeoDash | 8: BrickRacer)
  // =========================================================================
  static const uint8_t MATRIX_W = 32;
  static const uint8_t MATRIX_H = 8;
  static const uint16_t MAX_SNAKE_LEN = 256;

  enum ActiveMode : uint8_t {
    MODE_WLED        = 0,
    MODE_SNAKE       = 1,
    MODE_TETRIS      = 2,
    MODE_PONG        = 3,
    MODE_BREAKOUT    = 4,
    MODE_FROGGER     = 5,
    MODE_STARFIGHTER = 6,
    MODE_GEODASH     = 7,
    MODE_RACER       = 8
  };

  ActiveMode activeMode = MODE_WLED;
  bool customSerpentine = true;
  bool customColumnMajor = true;

  // --- 1. Snake State ---
  enum SnakeDir : uint8_t {
    DIR_RIGHT = 0,
    DIR_DOWN  = 1,
    DIR_LEFT  = 2,
    DIR_UP    = 3
  };

  struct Point2D {
    int8_t x;
    int8_t y;
  };

  enum SnakePalette : uint8_t {
    SNAKE_PAL_RAINBOW = 0,
    SNAKE_PAL_NEON    = 1,
    SNAKE_PAL_INFERNO = 2,
    SNAKE_PAL_MATRIX  = 3,
    SNAKE_PAL_OCEAN   = 4,
    SNAKE_PAL_WLED    = 5,
    SNAKE_PAL_COUNT   = 6
  };

  bool snakePaused = false;
  bool snakeGameOver = false;
  bool snakeWallWrap = true;
  uint8_t snakePalette = SNAKE_PAL_RAINBOW;

  Point2D snakeBody[MAX_SNAKE_LEN];
  uint16_t snakeLen = 3;
  uint16_t snakeScore = 0;
  uint16_t snakeHighScore = 0;
  uint8_t snakePendingGrowth = 0;
  SnakeDir snakeDir = DIR_RIGHT;
  SnakeDir nextSnakeDir = DIR_RIGHT;
  Point2D foodPos = {16, 4};

  // Snake Power-Up (Golden Bonus Orb: grants +2 or +3 random length & points)
  static const uint32_t SNAKE_POWERUP_LIFETIME_MS = 9000;
  bool snakePowerUpActive = false;
  Point2D snakePowerUpPos = {0, 0};
  uint8_t snakePowerUpBonus = 2;
  uint8_t snakePowerUpCooldown = 3;
  uint32_t snakePowerUpSpawnMs = 0;

  uint32_t lastSnakeStepMs = 0;
  uint16_t baseSnakeIntervalMs = 150;
  uint16_t currentSnakeIntervalMs = 150;
  uint32_t gameOverAnimMs = 0;

  // --- 2. Tetris State (8 columns wide x 32 rows tall) ---
  static const uint8_t TETRIS_W = 8;
  static const uint8_t TETRIS_H = 32;

  uint8_t tetrisBoard[TETRIS_H][TETRIS_W];
  bool tetrisPaused = false;
  bool tetrisGameOver = false;
  bool tetrisVerticalHold = false;

  int8_t curPieceType = 0;
  int8_t nextPieceType = 1;
  int8_t curRotation = 0;
  int8_t curPieceX = 2;
  int8_t curPieceY = 0;

  uint16_t tetrisScore = 0;
  uint16_t tetrisHighScore = 0;
  uint16_t tetrisLines = 0;
  uint32_t lastTetrisFallMs = 0;
  uint32_t lastTetrisMoveMs = 0;
  uint16_t baseTetrisFallMs = 450;

  // --- 3. Pong State (32x8 Horizontal Arena: Left Paddle vs Right AI / 2P) ---
  static const uint8_t PONG_PADDLE_H = 3;
  static const uint8_t PONG_WIN_SCORE = 7;

  bool pongPaused = false;
  bool pongGameOver = false;
  bool pongTwoPlayer = false; // Toggle with X button: 1P vs AI or 2P (Left Stick vs Right Stick!)
  int8_t pongLeftY = 2;       // 0..(MATRIX_H - PONG_PADDLE_H)
  int8_t pongRightY = 2;
  float pongBallX = 16.0f;
  float pongBallY = 4.0f;
  float pongBallVX = -0.65f;
  float pongBallVY = 0.30f;
  uint8_t pongScoreLeft = 0;
  uint8_t pongScoreRight = 0;
  uint16_t pongWinStreak = 0;
  uint16_t pongHighScore = 0;
  uint32_t lastPongStepMs = 0;
  uint32_t lastPongPaddleMs = 0;

  // --- 4. Breakout State (8x32 Vertical Brick Tower or 32x8 Horizontal) ---
  // Played horizontally along the 32x8 panel:
  // Player paddle is at x = 0 (3 pixels tall along y = 0..7),
  // 6 columns of colorful bricks occupy x = 24..29 (8 bricks per column = 48 bricks total)
  static const uint8_t BREAKOUT_COLS = 6;
  static const uint8_t BREAKOUT_ROWS = 8;
  static const uint8_t BREAKOUT_PADDLE_H = 3;

  uint8_t breakoutBricks[BREAKOUT_COLS]; // Bitmask of 8 rows per brick column (x = 24..29)
  bool breakoutPaused = false;
  bool breakoutGameOver = false;
  uint8_t breakoutLives = 3;
  uint16_t breakoutScore = 0;
  uint16_t breakoutHighScore = 0;
  int8_t breakoutPaddleY = 2;
  float breakoutBallX = 2.0f;
  float breakoutBallY = 3.5f;
  float breakoutBallVX = 0.65f;
  float breakoutBallVY = 0.30f;
  uint32_t lastBreakoutStepMs = 0;
  uint32_t lastBreakoutPaddleMs = 0;

  // --- 5. Frogger State (32x8 Horizontal Crossing: Start y=7 -> Highway -> Median -> River -> 4 Lily Pads y=0) ---
  static const uint8_t FROGGER_HOME_COUNT = 4;
  int8_t frogX = 15;
  int8_t frogY = 7;
  int8_t froggerMinY = 7;
  uint8_t froggerLives = 3;
  uint8_t froggerLevel = 1;
  uint16_t froggerScore = 0;
  uint16_t froggerHighScore = 0;
  bool froggerPaused = false;
  bool froggerGameOver = false;
  bool froggerHomes[FROGGER_HOME_COUNT] = {false, false, false, false};
  uint32_t froggerLanes[MATRIX_H] = {0};
  uint32_t froggerLaneLastMs[MATRIX_H] = {0};
  uint32_t froggerSplashUntilMs = 0;
  uint32_t lastFroggerMoveMs = 0;

  // --- 6. Starfighter State (Original 32x8 Horizontal Neon Space Shooter) ---
  static const uint8_t MAX_SF_BULLETS = 10;
  static const uint8_t MAX_SF_ENEMIES = 12;
  static const uint8_t MAX_SF_SPARKS  = 8;
  static const uint8_t MAX_SF_STARS   = 6;

  struct SfBullet {
    bool active;
    float x;
    int8_t y;
  };
  struct SfEnemy {
    bool active;
    float x;
    float y;
    float vx;
    float vy;
    uint8_t hp;
    uint8_t type; // 0: Scout (Red, 1HP), 1: Weaver (Purple, 1HP), 2: Cruiser (Orange, 2HP)
    uint8_t hitFlash;
  };
  struct SfSpark {
    bool active;
    int8_t x;
    int8_t y;
    uint8_t ttl;
  };
  struct SfStar {
    float x;
    int8_t y;
    float speed;
  };

  int8_t sfShipX = 2;
  int8_t sfShipY = 3;
  uint8_t sfLives = 3;
  uint8_t sfBombs = 1;
  uint8_t sfWave = 1;
  uint16_t sfKills = 0;
  uint16_t sfScore = 0;
  uint16_t sfHighScore = 0;
  bool sfPaused = false;
  bool sfGameOver = false;
  uint32_t sfInvulnUntilMs = 0;
  uint32_t sfBombFlashUntilMs = 0;
  uint32_t lastSfStepMs = 0;
  uint32_t lastSfMoveMs = 0;
  uint32_t lastSfFireMs = 0;
  uint32_t lastSfSpawnMs = 0;
  SfBullet sfBullets[MAX_SF_BULLETS];
  SfEnemy  sfEnemies[MAX_SF_ENEMIES];
  SfSpark  sfSparks[MAX_SF_SPARKS];
  SfStar   sfStars[MAX_SF_STARS];

  // --- 7. Geometry Dash State (Procedural 32x8 Runner + Platform Landing Ripples) ---
  static const int8_t  DASH_PLAYER_X    = 5;
  static const uint8_t MAX_DASH_RIPPLES = 5;

  struct DashRipple {
    bool active;
    float originX;
    int8_t surfaceY;
    float radius;
    uint8_t hue;
  };

  uint8_t dashSolid[MATRIX_W] = {0}; // Bitmask per column (bit y = solid floor/platform at row y)
  uint8_t dashSpike[MATRIX_W] = {0}; // Bitmask per column (bit y = spike hazard at row y)
  float dashY = 6.0f;
  float dashVY = 0.0f;
  bool dashOnGround = true;
  bool dashJumpHeld = false;
  bool dashJumpQueued = false;
  uint8_t dashCoyoteTicks = 0;
  float dashScrollAccum = 0.0f;
  float dashSpeed = 0.48f;
  uint8_t dashPattern = 0;
  uint8_t dashPatternLeft = 0;
  uint8_t dashSafeCols = 0;
  uint8_t dashRippleHue = 135;
  uint8_t dashLevel = 1;
  uint16_t dashScore = 0;
  uint16_t dashHighScore = 0;
  bool dashPaused = false;
  bool dashGameOver = false;
  uint32_t lastDashStepMs = 0;
  DashRipple dashRipples[MAX_DASH_RIPPLES];

  // --- 8. Classic Brick Racer State (Exact 4x3 LCD Brick Game Car on 32x8 2-Lane Track) ---
  static const int8_t  RACER_PLAYER_X = 2;
  static const uint8_t MAX_RACER_CARS = 4;

  struct RacerCar {
    bool active;
    int8_t x;
    uint8_t lane;  // 0 = top (y=1..3), 1 = bottom (y=4..6)
    uint8_t colorIdx;
    bool scored;
  };

  uint8_t racerLane = 0;
  bool racerTurbo = false;
  uint8_t racerScrollPhase = 0;
  uint8_t racerSpeedLevel = 1;
  uint16_t racerPassed = 0;
  uint16_t racerScore = 0;
  uint16_t racerHighScore = 0;
  bool racerPaused = false;
  bool racerGameOver = false;
  uint32_t lastRacerStepMs = 0;
  RacerCar racerCars[MAX_RACER_CARS];

  // --- Shared Persistent High-Score State (All 8 Games) ---
  bool highScoreDirty = false;
  bool newRecordThisRun = false;

  void updateHighScore(uint16_t score, uint16_t& highScore) {
    if (score > highScore) {
      highScore = score;
      highScoreDirty = true;
      newRecordThisRun = true;
    }
  }

  void flushHighScoresIfDirty() {
    if (highScoreDirty) {
      highScoreDirty = false;
      configNeedsWrite = true;
    }
  }

  void resetAllHighScores() {
    snakeHighScore = 0;
    tetrisHighScore = 0;
    pongWinStreak = 0;
    pongHighScore = 0;
    breakoutHighScore = 0;
    froggerHighScore = 0;
    sfHighScore = 0;
    dashHighScore = 0;
    racerHighScore = 0;
    highScoreDirty = false;
    newRecordThisRun = false;
    configNeedsWrite = true;
  }

  // =========================================================================
  // 8x32 Pixel Addressing Helpers
  // =========================================================================
  uint16_t xyToIndex(uint8_t x, uint8_t y) {
    if (customColumnMajor) {
      if (customSerpentine && (x & 0x01)) {
        return (x * MATRIX_H) + (MATRIX_H - 1 - y);
      }
      return (x * MATRIX_H) + y;
    } else {
      if (customSerpentine && (y & 0x01)) {
        return (y * MATRIX_W) + (MATRIX_W - 1 - x);
      }
      return (y * MATRIX_W) + x;
    }
  }

  void setMatrixPixel(uint8_t x, uint8_t y, uint32_t rgbwColor) {
    if (x >= MATRIX_W || y >= MATRIX_H) return;
  #ifndef WLED_DISABLE_2D
    if (strip.isMatrix) {
      strip.setPixelColorXY(x, y, rgbwColor);
      return;
    }
  #endif
    uint16_t idx = xyToIndex(x, y);
    if (idx < strip.getLengthTotal()) {
      strip.setPixelColor(idx, rgbwColor);
    }
  }

  void clearMatrix() {
    uint32_t bg = RGBW32(0, 0, 0, 0);
    for (uint8_t y = 0; y < MATRIX_H; y++) {
      for (uint8_t x = 0; x < MATRIX_W; x++) {
        setMatrixPixel(x, y, bg);
      }
    }
  }

  void setTetrisCell(int8_t col, int8_t row, uint32_t color) {
    if (col < 0 || col >= TETRIS_W || row < 0 || row >= TETRIS_H) return;
    setMatrixPixel((uint8_t)row, (uint8_t)col, color);
  }

  // =========================================================================
  // 5x7 Pixel Font & Scrolling "GAME OVER" + Score Marquee Renderer
  // =========================================================================
  void getGlyph5x7(char c, uint8_t outCols[5]) {
    if (c >= 'a' && c <= 'z') c -= 32;
    switch (c) {
      case 'A': outCols[0]=0x7E; outCols[1]=0x11; outCols[2]=0x11; outCols[3]=0x11; outCols[4]=0x7E; break;
      case 'B': outCols[0]=0x7F; outCols[1]=0x49; outCols[2]=0x49; outCols[3]=0x49; outCols[4]=0x36; break;
      case 'C': outCols[0]=0x3E; outCols[1]=0x41; outCols[2]=0x41; outCols[3]=0x41; outCols[4]=0x22; break;
      case 'D': outCols[0]=0x7F; outCols[1]=0x41; outCols[2]=0x41; outCols[3]=0x22; outCols[4]=0x1C; break;
      case 'E': outCols[0]=0x7F; outCols[1]=0x49; outCols[2]=0x49; outCols[3]=0x49; outCols[4]=0x41; break;
      case 'F': outCols[0]=0x7F; outCols[1]=0x09; outCols[2]=0x09; outCols[3]=0x09; outCols[4]=0x01; break;
      case 'G': outCols[0]=0x3E; outCols[1]=0x41; outCols[2]=0x49; outCols[3]=0x49; outCols[4]=0x7A; break;
      case 'H': outCols[0]=0x7F; outCols[1]=0x08; outCols[2]=0x08; outCols[3]=0x08; outCols[4]=0x7F; break;
      case 'I': outCols[0]=0x00; outCols[1]=0x41; outCols[2]=0x7F; outCols[3]=0x41; outCols[4]=0x00; break;
      case 'K': outCols[0]=0x7F; outCols[1]=0x08; outCols[2]=0x14; outCols[3]=0x22; outCols[4]=0x41; break;
      case 'L': outCols[0]=0x7F; outCols[1]=0x40; outCols[2]=0x40; outCols[3]=0x40; outCols[4]=0x40; break;
      case 'M': outCols[0]=0x7F; outCols[1]=0x02; outCols[2]=0x0C; outCols[3]=0x02; outCols[4]=0x7F; break;
      case 'N': outCols[0]=0x7F; outCols[1]=0x04; outCols[2]=0x08; outCols[3]=0x10; outCols[4]=0x7F; break;
      case 'O': outCols[0]=0x3E; outCols[1]=0x41; outCols[2]=0x41; outCols[3]=0x41; outCols[4]=0x3E; break;
      case 'P': outCols[0]=0x7F; outCols[1]=0x09; outCols[2]=0x09; outCols[3]=0x09; outCols[4]=0x06; break;
      case 'R': outCols[0]=0x7F; outCols[1]=0x09; outCols[2]=0x19; outCols[3]=0x29; outCols[4]=0x46; break;
      case 'S': outCols[0]=0x46; outCols[1]=0x49; outCols[2]=0x49; outCols[3]=0x49; outCols[4]=0x31; break;
      case 'T': outCols[0]=0x01; outCols[1]=0x01; outCols[2]=0x7F; outCols[3]=0x01; outCols[4]=0x01; break;
      case 'U': outCols[0]=0x3F; outCols[1]=0x40; outCols[2]=0x40; outCols[3]=0x40; outCols[4]=0x3F; break;
      case 'V': outCols[0]=0x1F; outCols[1]=0x20; outCols[2]=0x40; outCols[3]=0x20; outCols[4]=0x1F; break;
      case 'W': outCols[0]=0x3F; outCols[1]=0x40; outCols[2]=0x38; outCols[3]=0x40; outCols[4]=0x3F; break;
      case 'X': outCols[0]=0x63; outCols[1]=0x14; outCols[2]=0x08; outCols[3]=0x14; outCols[4]=0x63; break;
      case 'Y': outCols[0]=0x07; outCols[1]=0x08; outCols[2]=0x70; outCols[3]=0x08; outCols[4]=0x07; break;
      case '0': outCols[0]=0x3E; outCols[1]=0x51; outCols[2]=0x49; outCols[3]=0x45; outCols[4]=0x3E; break;
      case '1': outCols[0]=0x00; outCols[1]=0x42; outCols[2]=0x7F; outCols[3]=0x40; outCols[4]=0x00; break;
      case '2': outCols[0]=0x42; outCols[1]=0x61; outCols[2]=0x51; outCols[3]=0x49; outCols[4]=0x46; break;
      case '3': outCols[0]=0x21; outCols[1]=0x41; outCols[2]=0x45; outCols[3]=0x4B; outCols[4]=0x31; break;
      case '4': outCols[0]=0x18; outCols[1]=0x14; outCols[2]=0x12; outCols[3]=0x7F; outCols[4]=0x10; break;
      case '5': outCols[0]=0x27; outCols[1]=0x45; outCols[2]=0x45; outCols[3]=0x45; outCols[4]=0x39; break;
      case '6': outCols[0]=0x3C; outCols[1]=0x4A; outCols[2]=0x49; outCols[3]=0x49; outCols[4]=0x30; break;
      case '7': outCols[0]=0x01; outCols[1]=0x71; outCols[2]=0x09; outCols[3]=0x05; outCols[4]=0x03; break;
      case '8': outCols[0]=0x36; outCols[1]=0x49; outCols[2]=0x49; outCols[3]=0x49; outCols[4]=0x36; break;
      case '9': outCols[0]=0x06; outCols[1]=0x49; outCols[2]=0x49; outCols[3]=0x29; outCols[4]=0x1E; break;
      case ':': outCols[0]=0x00; outCols[1]=0x00; outCols[2]=0x14; outCols[3]=0x00; outCols[4]=0x00; break;
      case '-': outCols[0]=0x00; outCols[1]=0x08; outCols[2]=0x08; outCols[3]=0x08; outCols[4]=0x00; break;
      case '!': outCols[0]=0x00; outCols[1]=0x00; outCols[2]=0x5F; outCols[3]=0x00; outCols[4]=0x00; break;
      default:  outCols[0]=0x00; outCols[1]=0x00; outCols[2]=0x00; outCols[3]=0x00; outCols[4]=0x00; break;
    }
  }

  void renderScrollingGameOver(uint16_t scoreVal, const char* customPrefix = nullptr) {
    clearMatrix();

    char msg[40];
    if (customPrefix) {
      snprintf(msg, sizeof(msg), "%s %u", customPrefix, (unsigned)scoreVal);
    } else if (newRecordThisRun) {
      snprintf(msg, sizeof(msg), "NEW BEST! SCORE:%u", (unsigned)scoreVal);
    } else {
      snprintf(msg, sizeof(msg), "GAME OVER! SCORE:%u", (unsigned)scoreVal);
    }

    int16_t len = strlen(msg);
    int16_t textPixelWidth = len * 6; // 5 cols + 1 col spacing per char
    int16_t totalCycleCols = MATRIX_W + textPixelWidth + 8;

    // Advance 1 pixel column every 60ms (~16.6 cols/sec for smooth readability on 32x8)
    uint32_t elapsedMs = millis() - gameOverAnimMs;
    int16_t scrollOffset = (elapsedMs / 60) % totalCycleCols;
    int16_t startX = MATRIX_W - scrollOffset;

    for (int16_t i = 0; i < len; i++) {
      int16_t charX = startX + (i * 6);
      if (charX + 5 < 0 || charX >= MATRIX_W) continue;

      uint8_t cols[5];
      getGlyph5x7(msg[i], cols);

      // Color "GAME OVER!" in fiery Red/Orange gradient, and "SCORE:xx" in bright Gold/Cyan
      bool isScorePart = (i >= 10);
      for (int8_t cx = 0; cx < 5; cx++) {
        int16_t px = charX + cx;
        if (px < 0 || px >= MATRIX_W) continue;
        uint8_t colBits = cols[cx];
        for (int8_t cy = 0; cy < 7; cy++) {
          if (colBits & (1 << cy)) {
            uint32_t pixColor;
            if (isScorePart) {
              pixColor = (cy < 3) ? RGBW32(255, 235, 40, 0) : RGBW32(255, 165, 0, 0);
            } else {
              pixColor = (cy < 3) ? RGBW32(255, 70, 10, 0) : RGBW32(230, 0, 25, 0);
            }
            setMatrixPixel((uint8_t)px, (uint8_t)cy, pixColor);
          }
        }
      }
    }
  }

  // =========================================================================
  // 1. Snake Game Logic
  // =========================================================================
  bool isSnakeCellOccupied(int8_t x, int8_t y, bool checkFood, bool checkPowerUp) {
    for (uint16_t i = 0; i < snakeLen; i++) {
      if (snakeBody[i].x == x && snakeBody[i].y == y) return true;
    }
    if (checkFood && foodPos.x == x && foodPos.y == y) return true;
    if (checkPowerUp && snakePowerUpActive && snakePowerUpPos.x == x && snakePowerUpPos.y == y) return true;
    return false;
  }

  void spawnFood() {
    for (uint16_t attempts = 0; attempts < 512; attempts++) {
      int8_t fx = random(0, MATRIX_W);
      int8_t fy = random(0, MATRIX_H);
      if (!isSnakeCellOccupied(fx, fy, false, true)) {
        foodPos.x = fx;
        foodPos.y = fy;
        return;
      }
    }
  }

  void spawnSnakePowerUp() {
    for (uint16_t attempts = 0; attempts < 512; attempts++) {
      int8_t px = random(0, MATRIX_W);
      int8_t py = random(0, MATRIX_H);
      if (!isSnakeCellOccupied(px, py, true, false)) {
        snakePowerUpPos.x = px;
        snakePowerUpPos.y = py;
        snakePowerUpBonus = (uint8_t)random(2, 4); // Randomly grants +2 or +3 extra length
        snakePowerUpActive = true;
        snakePowerUpSpawnMs = millis();
        return;
      }
    }
  }

  void resetSnakeGame() {
    flushHighScoresIfDirty();
    newRecordThisRun = false;
    snakeLen = 3;
    snakeScore = 0;
    snakePendingGrowth = 0;
    snakeDir = DIR_RIGHT;
    nextSnakeDir = DIR_RIGHT;
    snakeGameOver = false;
    snakePaused = false;
    snakePowerUpActive = false;
    snakePowerUpBonus = 2;
    snakePowerUpCooldown = (uint8_t)random(2, 5);
    snakePowerUpSpawnMs = 0;

    int8_t startX = MATRIX_W / 4;
    int8_t startY = MATRIX_H / 2;
    for (uint16_t i = 0; i < snakeLen; i++) {
      snakeBody[i].x = startX - i;
      snakeBody[i].y = startY;
    }
    spawnFood();
    lastSnakeStepMs = millis();
  }

  void queueSnakeDirection(SnakeDir candidate) {
    if ((snakeDir == DIR_LEFT  && candidate == DIR_RIGHT) ||
        (snakeDir == DIR_RIGHT && candidate == DIR_LEFT)  ||
        (snakeDir == DIR_UP    && candidate == DIR_DOWN)  ||
        (snakeDir == DIR_DOWN  && candidate == DIR_UP)) {
      return;
    }
    nextSnakeDir = candidate;
  }

  void stepSnakeGame() {
    if (activeMode != MODE_SNAKE || snakePaused || snakeGameOver) return;

    // Expire active power-up if its lifetime has elapsed
    if (snakePowerUpActive && (millis() - snakePowerUpSpawnMs >= SNAKE_POWERUP_LIFETIME_MS)) {
      snakePowerUpActive = false;
      snakePowerUpCooldown = (uint8_t)random(3, 6);
    }

    snakeDir = nextSnakeDir;
    Point2D newHead = snakeBody[0];

    switch (snakeDir) {
      case DIR_RIGHT: newHead.x++; break;
      case DIR_LEFT:  newHead.x--; break;
      case DIR_DOWN:  newHead.y++; break;
      case DIR_UP:    newHead.y--; break;
    }

    if (snakeWallWrap) {
      if (newHead.x < 0) newHead.x = MATRIX_W - 1;
      else if (newHead.x >= MATRIX_W) newHead.x = 0;
      if (newHead.y < 0) newHead.y = MATRIX_H - 1;
      else if (newHead.y >= MATRIX_H) newHead.y = 0;
    } else {
      if (newHead.x < 0 || newHead.x >= MATRIX_W || newHead.y < 0 || newHead.y >= MATRIX_H) {
        snakeGameOver = true;
        gameOverAnimMs = millis();
        queueRumble(90, 50, 35, 0, 0, 0, 0, 3);
        return;
      }
    }

    bool ateFood = (newHead.x == foodPos.x && newHead.y == foodPos.y);
    bool atePowerUp = (snakePowerUpActive && newHead.x == snakePowerUpPos.x && newHead.y == snakePowerUpPos.y);
    bool willGrow = (ateFood || atePowerUp || snakePendingGrowth > 0) && (snakeLen < MAX_SNAKE_LEN);
    uint16_t checkLimit = willGrow ? snakeLen : (snakeLen - 1);

    for (uint16_t i = 0; i < checkLimit; i++) {
      if (snakeBody[i].x == newHead.x && snakeBody[i].y == newHead.y) {
        snakeGameOver = true;
        gameOverAnimMs = millis();
        queueRumble(90, 50, 35, 0, 0, 0, 0, 3);
        return;
      }
    }

    if (ateFood) {
      snakePendingGrowth++;
      snakeScore++;
      updateHighScore(snakeScore, snakeHighScore);
      queueRumble(0, 45, 8, 0, 0, 0, 0, 1); // Crisp light bite tap
    }

    if (atePowerUp) {
      uint8_t bonus = (snakePowerUpBonus >= 2 && snakePowerUpBonus <= 3) ? snakePowerUpBonus : 2;
      snakePendingGrowth += bonus;
      snakeScore += bonus;
      updateHighScore(snakeScore, snakeHighScore);
      queueRumble(55, 80, 10, 30, 30, 6, 1, 2); // Celebratory double-pulse + trigger shimmer
      snakePowerUpActive = false;
      snakePowerUpCooldown = (uint8_t)random(3, 6);
    }

    if (snakePendingGrowth > 0 && snakeLen < MAX_SNAKE_LEN) {
      snakeLen++;
      snakePendingGrowth--;
    } else if (snakeLen >= MAX_SNAKE_LEN) {
      snakePendingGrowth = 0;
    }

    for (uint16_t i = snakeLen - 1; i > 0; i--) {
      snakeBody[i] = snakeBody[i - 1];
    }
    snakeBody[0] = newHead;

    if (ateFood) {
      spawnFood();
      if (!snakePowerUpActive) {
        if (snakePowerUpCooldown <= 1) {
          spawnSnakePowerUp();
        } else {
          snakePowerUpCooldown--;
        }
      }
    }
  }

  uint32_t getSnakeSegmentColor(uint16_t segIdx) {
    if (segIdx == 0 && snakePaused) {
      return RGBW32(255, 180, 0, 0);
    }

    switch (snakePalette) {
      case SNAKE_PAL_NEON: {
        if (segIdx == 0) return RGBW32(255, 225, 255, 0);
        // Smooth synthwave oscillation between hot magenta (210) and electric cyan (135)
        uint8_t phase = (uint8_t)((segIdx * 7) % 150);
        uint8_t dist = (phase < 75) ? phase : (150 - phase);
        uint8_t hue = (uint8_t)(210 - dist);
        CRGB c = CHSV(hue, 255, 220);
        return RGBW32(c.r, c.g, c.b, 0);
      }
      case SNAKE_PAL_INFERNO: {
        if (segIdx == 0) return RGBW32(255, 250, 170, 0);
        uint8_t drop = (uint8_t)min((uint16_t)38, (uint16_t)(segIdx * 2));
        uint8_t hue = (uint8_t)(38 - drop);
        uint8_t val = (uint8_t)max(100, 235 - (int)(segIdx * 3));
        CRGB c = CHSV(hue, 255, val);
        return RGBW32(c.r, c.g, c.b, 0);
      }
      case SNAKE_PAL_MATRIX: {
        if (segIdx == 0) return RGBW32(190, 255, 200, 0);
        uint8_t g = (uint8_t)max(60, 235 - (int)(segIdx * 6));
        uint8_t b = (uint8_t)max(0, 45 - (int)(segIdx * 3));
        return RGBW32(0, g, b, 0);
      }
      case SNAKE_PAL_OCEAN: {
        if (segIdx == 0) return RGBW32(220, 248, 255, 0);
        uint8_t hue = (uint8_t)(128 + min((uint16_t)44, (uint16_t)(segIdx * 2)));
        uint8_t val = (uint8_t)max(110, 230 - (int)(segIdx * 2));
        CRGB c = CHSV(hue, 240, val);
        return RGBW32(c.r, c.g, c.b, 0);
      }
      case SNAKE_PAL_WLED: {
        if (segIdx == 0) return RGBW32(255, 255, 255, 0);
        return strip.getMainSegment().color_from_palette((uint16_t)((segIdx * 12) & 0xFF), false, false, 0, 220);
      }
      case SNAKE_PAL_RAINBOW:
      default: {
        if (segIdx == 0) return RGBW32(220, 255, 255, 0);
        uint8_t hue = (uint8_t)(96 + (segIdx * 5));
        CRGB c = CHSV(hue, 240, 210);
        return RGBW32(c.r, c.g, c.b, 0);
      }
    }
  }

  void renderSnakeOverlay() {
    clearMatrix();

    if (snakeGameOver) {
      // For the first 1.2s, flash the crashed snake in red; then scroll "GAME OVER! SCORE:X" across the 32x8 matrix
      if (millis() - gameOverAnimMs < 1200) {
        bool flashOn = ((millis() - gameOverAnimMs) / 200) % 2 == 0;
        for (uint16_t i = 0; i < snakeLen; i++) {
          uint32_t c = flashOn ? RGBW32(255, 15, 0, 0) : RGBW32(60, 0, 0, 0);
          setMatrixPixel(snakeBody[i].x, snakeBody[i].y, c);
        }
      } else {
        renderScrollingGameOver(snakeScore);
      }
      return;
    }

    uint8_t pulse = beatsin8_t(90, 140, 255);
    setMatrixPixel(foodPos.x, foodPos.y, RGBW32(pulse, 0, 30, 0));

    // Render active Golden Power-Up (+2/+3 length) with shimmer & urgent blink in last 2 seconds
    if (snakePowerUpActive) {
      uint32_t elapsed = millis() - snakePowerUpSpawnMs;
      bool blinkVisible = true;
      if (elapsed + 2000 >= SNAKE_POWERUP_LIFETIME_MS) {
        blinkVisible = ((elapsed / 120) % 2) == 0;
      }
      if (blinkVisible) {
        uint8_t shimmer = beatsin8_t(180, 160, 255);
        // Bright Gold (+2) or Electric Cyan-Gold sparkle (+3)
        uint32_t puColor = (snakePowerUpBonus >= 3)
          ? RGBW32(shimmer, 255, 140, 0)
          : RGBW32(255, shimmer, 0, 0);
        setMatrixPixel(snakePowerUpPos.x, snakePowerUpPos.y, puColor);
      }
    }

    for (int16_t i = snakeLen - 1; i >= 0; i--) {
      setMatrixPixel(snakeBody[i].x, snakeBody[i].y, getSnakeSegmentColor((uint16_t)i));
    }
  }

  // =========================================================================
  // 2. Tetris Game Logic (8x32 Well)
  // =========================================================================
  bool tetrisCheckCollision(int8_t px, int8_t py, int8_t rot) {
    uint16_t mask = TETROMINO_SHAPES[curPieceType][rot & 0x03];
    for (int8_t r = 0; r < 4; r++) {
      for (int8_t c = 0; c < 4; c++) {
        if (mask & (0x8000 >> (r * 4 + c))) {
          int8_t bx = px + c;
          int8_t by = py + r;
          if (bx < 0 || bx >= TETRIS_W || by >= TETRIS_H) return true;
          if (by >= 0 && tetrisBoard[by][bx] != 0) return true;
        }
      }
    }
    return false;
  }

  void spawnTetrisPiece() {
    curPieceType = nextPieceType;
    nextPieceType = random(0, 7);
    curRotation = 0;
    curPieceX = (TETRIS_W / 2) - 2;
    curPieceY = 0;

    if (tetrisCheckCollision(curPieceX, curPieceY, curRotation)) {
      tetrisGameOver = true;
      gameOverAnimMs = millis();
      queueRumble(90, 45, 40, 0, 0, 0, 0, 3);
    }
  }

  void resetTetrisGame() {
    flushHighScoresIfDirty();
    newRecordThisRun = false;
    memset(tetrisBoard, 0, sizeof(tetrisBoard));
    tetrisScore = 0;
    tetrisLines = 0;
    tetrisPaused = false;
    tetrisGameOver = false;
    nextPieceType = random(0, 7);
    spawnTetrisPiece();
    lastTetrisFallMs = millis();
  }

  void lockTetrisPieceAndClearLines() {
    uint16_t mask = TETROMINO_SHAPES[curPieceType][curRotation & 0x03];
    for (int8_t r = 0; r < 4; r++) {
      for (int8_t c = 0; c < 4; c++) {
        if (mask & (0x8000 >> (r * 4 + c))) {
          int8_t bx = curPieceX + c;
          int8_t by = curPieceY + r;
          if (bx >= 0 && bx < TETRIS_W && by >= 0 && by < TETRIS_H) {
            tetrisBoard[by][bx] = curPieceType + 1;
          }
        }
      }
    }

    uint8_t cleared = 0;
    for (int8_t row = TETRIS_H - 1; row >= 0; row--) {
      bool full = true;
      for (uint8_t col = 0; col < TETRIS_W; col++) {
        if (tetrisBoard[row][col] == 0) {
          full = false;
          break;
        }
      }
      if (full) {
        cleared++;
        for (int8_t pull = row; pull > 0; pull--) {
          memcpy(tetrisBoard[pull], tetrisBoard[pull - 1], TETRIS_W);
        }
        memset(tetrisBoard[0], 0, TETRIS_W);
        row++;
      }
    }

    if (cleared > 0) {
      static const uint16_t LINE_POINTS[5] = {0, 10, 30, 60, 100};
      tetrisLines += cleared;
      tetrisScore += LINE_POINTS[min((uint8_t)4, cleared)];
      updateHighScore(tetrisScore, tetrisHighScore);
      if (cleared >= 4) {
        queueRumble(90, 100, 12, 50, 50, 6, 2, 3); // 4-line TETRIS triple celebration!
      } else {
        queueRumble((uint8_t)(40 + cleared * 15), 70, (uint8_t)(12 + cleared * 4), 0, 0, 0, 0, 2);
      }
    } else {
      queueRumble(25, 35, 6, 0, 0, 0, 0, 1); // Subtle piece-lock click
    }

    spawnTetrisPiece();
  }

  void rotateTetrisPiece(int8_t dir) {
    int8_t candRot = (curRotation + dir + 4) & 0x03;
    static const int8_t KICKS[4] = {0, -1, 1, -2};
    for (uint8_t k = 0; k < 4; k++) {
      if (!tetrisCheckCollision(curPieceX + KICKS[k], curPieceY, candRot)) {
        curPieceX += KICKS[k];
        curRotation = candRot;
        return;
      }
    }
  }

  void stepTetrisGame() {
    if (activeMode != MODE_TETRIS || tetrisPaused || tetrisGameOver) return;

    if (!tetrisCheckCollision(curPieceX, curPieceY + 1, curRotation)) {
      curPieceY++;
    } else {
      lockTetrisPieceAndClearLines();
    }
  }

  void renderTetrisOverlay() {
    if (tetrisGameOver && (millis() - gameOverAnimMs >= 1200)) {
      renderScrollingGameOver(tetrisScore);
      return;
    }
    for (int8_t row = 0; row < TETRIS_H; row++) {
      for (int8_t col = 0; col < TETRIS_W; col++) {
        uint8_t cell = tetrisBoard[row][col];
        if (tetrisGameOver) {
          bool flash = ((millis() - gameOverAnimMs) / 250) % 2 == 0;
          uint32_t c = (cell != 0) ? (flash ? RGBW32(200, 15, 0, 0) : TETROMINO_COLORS[cell]) : RGBW32(0, 0, 0, 0);
          setTetrisCell(col, row, c);
        } else {
          setTetrisCell(col, row, TETROMINO_COLORS[cell]);
        }
      }
    }

    if (tetrisGameOver) return;

    int8_t ghostY = curPieceY;
    while (!tetrisCheckCollision(curPieceX, ghostY + 1, curRotation)) {
      ghostY++;
    }
    uint16_t mask = TETROMINO_SHAPES[curPieceType][curRotation & 0x03];
    if (ghostY > curPieceY) {
      for (int8_t r = 0; r < 4; r++) {
        for (int8_t c = 0; c < 4; c++) {
          if (mask & (0x8000 >> (r * 4 + c))) {
            setTetrisCell(curPieceX + c, ghostY + r, RGBW32(22, 22, 28, 0));
          }
        }
      }
    }

    uint32_t activeCol = tetrisPaused ? RGBW32(255, 255, 255, 0) : TETROMINO_COLORS[curPieceType + 1];
    for (int8_t r = 0; r < 4; r++) {
      for (int8_t c = 0; c < 4; c++) {
        if (mask & (0x8000 >> (r * 4 + c))) {
          setTetrisCell(curPieceX + c, curPieceY + r, activeCol);
        }
      }
    }
  }

  // =========================================================================
  // 3. Pong Game Logic (32x8 Arena: Left Player vs Right AI or 2-Player)
  // =========================================================================
  void servePongBall(int8_t dirX) {
    pongBallX = (MATRIX_W / 2.0f);
    pongBallY = (MATRIX_H / 2.0f);
    pongBallVX = dirX * 0.65f;
    pongBallVY = (random(-40, 41) / 100.0f);
    if (fabs(pongBallVY) < 0.15f) pongBallVY = 0.22f;
  }

  void resetPongGame() {
    flushHighScoresIfDirty();
    newRecordThisRun = false;
    pongScoreLeft = 0;
    pongScoreRight = 0;
    pongLeftY = 2;
    pongRightY = 2;
    pongPaused = false;
    pongGameOver = false;
    servePongBall(1);
    lastPongStepMs = millis();
  }

  void stepPongGame() {
    if (activeMode != MODE_PONG || pongPaused || pongGameOver) return;

    pongBallX += pongBallVX;
    pongBallY += pongBallVY;

    // Top/Bottom wall bounce
    if (pongBallY <= 0.0f) {
      pongBallY = 0.0f;
      pongBallVY = fabs(pongBallVY);
    } else if (pongBallY >= (MATRIX_H - 1.0f)) {
      pongBallY = MATRIX_H - 1.0f;
      pongBallVY = -fabs(pongBallVY);
    }

    int8_t by = (int8_t)(pongBallY + 0.5f);

    // Left Paddle collision at x = 1
    if (pongBallVX < 0 && pongBallX <= 1.4f && pongBallX >= 0.4f) {
      if (by >= pongLeftY && by < (pongLeftY + PONG_PADDLE_H)) {
        pongBallX = 1.5f;
        pongBallVX = min(1.15f, (float)(fabs(pongBallVX) * 1.06f));
        float hitOffset = (pongBallY - (pongLeftY + 1.0f)); // -1..+1
        pongBallVY = constrain(pongBallVY + hitOffset * 0.25f, -0.75f, 0.75f);
        queueRumble(30, 20, 6, 45, 0, 0, 0, 1); // Left grip + LT bounce
      }
    }

    // Right Paddle collision at x = 30
    if (pongBallVX > 0 && pongBallX >= (MATRIX_W - 2.4f) && pongBallX <= (MATRIX_W - 1.4f)) {
      if (by >= pongRightY && by < (pongRightY + PONG_PADDLE_H)) {
        pongBallX = MATRIX_W - 2.5f;
        pongBallVX = -min(1.15f, (float)(fabs(pongBallVX) * 1.06f));
        float hitOffset = (pongBallY - (pongRightY + 1.0f));
        pongBallVY = constrain(pongBallVY + hitOffset * 0.25f, -0.75f, 0.75f);
        queueRumble(0, 25, 5, 0, 30, 0, 0, 1); // Right grip + RT bounce
      }
    }

    // AI tracking for Right Paddle when in 1-Player mode
    if (!pongTwoPlayer && pongBallVX > 0 && pongBallX > 12.0f) {
      int8_t centerR = pongRightY + 1;
      if (by > centerR && pongRightY < (MATRIX_H - PONG_PADDLE_H)) pongRightY++;
      else if (by < centerR && pongRightY > 0) pongRightY--;
    }

    // Scoring checks
    if (pongBallX < 0.0f) {
      pongScoreRight++;
      if (pongScoreRight >= PONG_WIN_SCORE) {
        pongWinStreak = 0;
        pongGameOver = true;
        gameOverAnimMs = millis();
        queueRumble(85, 40, 35, 0, 0, 0, 0, 3); // Match loss thud
      } else {
        queueRumble(45, 55, 14, 0, 0, 0, 0, 2);
        servePongBall(1);
      }
    } else if (pongBallX >= MATRIX_W) {
      pongScoreLeft++;
      if (pongScoreLeft >= PONG_WIN_SCORE) {
        pongWinStreak++;
        updateHighScore(pongWinStreak, pongHighScore);
        flushHighScoresIfDirty();
        pongGameOver = true;
        gameOverAnimMs = millis();
        queueRumble(60, 85, 14, 40, 40, 8, 1, 3); // Victory double-pulse
      } else {
        queueRumble(35, 60, 12, 0, 0, 0, 0, 2);
        servePongBall(-1);
      }
    }
  }

  void renderPongOverlay() {
    clearMatrix();

    // Subtle center net at x = 15..16
    for (uint8_t y = 0; y < MATRIX_H; y += 2) {
      setMatrixPixel(15, y, RGBW32(15, 15, 22, 0));
    }

    // Score pips along top row (Left player in Cyan from x=12..6, Right player in Magenta from x=19..25)
    for (uint8_t s = 0; s < min((uint8_t)7, pongScoreLeft); s++) {
      setMatrixPixel(13 - s, 0, RGBW32(0, 180, 255, 0));
    }
    for (uint8_t s = 0; s < min((uint8_t)7, pongScoreRight); s++) {
      setMatrixPixel(18 + s, 0, RGBW32(255, 0, 140, 0));
    }

    // Left Paddle (x = 0, Cyan)
    for (uint8_t i = 0; i < PONG_PADDLE_H; i++) {
      setMatrixPixel(0, pongLeftY + i, RGBW32(0, 240, 255, 0));
    }

    // Right Paddle (x = 31, Magenta for AI or Orange for 2P)
    uint32_t rightCol = pongTwoPlayer ? RGBW32(255, 140, 0, 0) : RGBW32(255, 20, 140, 0);
    for (uint8_t i = 0; i < PONG_PADDLE_H; i++) {
      setMatrixPixel(MATRIX_W - 1, pongRightY + i, rightCol);
    }

    // Ball or Scrolling Game Over
    if (pongGameOver) {
      renderScrollingGameOver(max(pongScoreLeft, pongScoreRight), (pongScoreLeft > pongScoreRight) ? "P1 WINS! SCORE:" : "P2 WINS! SCORE:");
      return;
    } else {
      uint8_t bx = constrain((int)(pongBallX + 0.5f), 0, MATRIX_W - 1);
      uint8_t by = constrain((int)(pongBallY + 0.5f), 0, MATRIX_H - 1);
      setMatrixPixel(bx, by, RGBW32(255, 255, 255, 0));
    }
  }

  // =========================================================================
  // 4. Breakout Game Logic (32x8 Matrix: Left Paddle at x=0, 6x8 Bricks at x=25..30)
  // =========================================================================
  void refillBreakoutBricks() {
    for (uint8_t c = 0; c < BREAKOUT_COLS; c++) {
      breakoutBricks[c] = 0xFF; // All 8 bricks in column active
    }
  }

  void serveBreakoutBall() {
    breakoutBallX = 2.0f;
    breakoutBallY = breakoutPaddleY + 1.0f;
    breakoutBallVX = 0.65f;
    breakoutBallVY = (random(0, 2) == 0) ? 0.30f : -0.30f;
  }

  void resetBreakoutGame() {
    flushHighScoresIfDirty();
    newRecordThisRun = false;
    refillBreakoutBricks();
    breakoutLives = 3;
    breakoutScore = 0;
    breakoutPaddleY = 2;
    breakoutPaused = false;
    breakoutGameOver = false;
    serveBreakoutBall();
    lastBreakoutStepMs = millis();
  }

  void stepBreakoutGame() {
    if (activeMode != MODE_BREAKOUT || breakoutPaused || breakoutGameOver) return;

    breakoutBallX += breakoutBallVX;
    breakoutBallY += breakoutBallVY;

    // Top/Bottom bounce (y = 0..7)
    if (breakoutBallY <= 0.0f) {
      breakoutBallY = 0.0f;
      breakoutBallVY = fabs(breakoutBallVY);
    } else if (breakoutBallY >= (MATRIX_H - 1.0f)) {
      breakoutBallY = MATRIX_H - 1.0f;
      breakoutBallVY = -fabs(breakoutBallVY);
    }

    // Far right wall bounce (x = 31)
    if (breakoutBallX >= (MATRIX_W - 1.0f)) {
      breakoutBallX = MATRIX_W - 1.0f;
      breakoutBallVX = -fabs(breakoutBallVX);
    }

    int8_t bx = (int8_t)(breakoutBallX + 0.5f);
    int8_t by = constrain((int)(breakoutBallY + 0.5f), 0, MATRIX_H - 1);

    // Paddle bounce at x = 1
    if (breakoutBallVX < 0 && breakoutBallX <= 1.5f && breakoutBallX >= 0.3f) {
      if (by >= breakoutPaddleY && by < (breakoutPaddleY + BREAKOUT_PADDLE_H)) {
        breakoutBallX = 1.6f;
        breakoutBallVX = fabs(breakoutBallVX);
        float offset = (breakoutBallY - (breakoutPaddleY + 1.0f));
        breakoutBallVY = constrain(breakoutBallVY + offset * 0.25f, -0.75f, 0.75f);
        queueRumble(25, 30, 5, 0, 0, 0, 0, 1); // Paddle bounce tap
      }
    }

    // Brick collision check (Bricks live at x = 25..30)
    if (bx >= 25 && bx < (25 + BREAKOUT_COLS)) {
      uint8_t colIdx = bx - 25;
      if (breakoutBricks[colIdx] & (1 << by)) {
        breakoutBricks[colIdx] &= ~(1 << by);
        breakoutBallVX = -breakoutBallVX;
        breakoutScore += 5;
        updateHighScore(breakoutScore, breakoutHighScore);

        // Check if all 48 bricks cleared -> next wave!
        bool anyLeft = false;
        for (uint8_t c = 0; c < BREAKOUT_COLS; c++) {
          if (breakoutBricks[c] != 0) {
            anyLeft = true;
            break;
          }
        }
        if (!anyLeft) {
          queueRumble(65, 90, 14, 40, 40, 8, 1, 3); // Wave cleared celebration!
          refillBreakoutBricks();
          breakoutBallVX = min(1.05f, (float)(fabs(breakoutBallVX) * 1.12f));
          serveBreakoutBall();
          return;
        } else {
          queueRumble(15, 55, 6, 0, 25, 0, 0, 1); // Brick shatter pop
        }
      }
    }

    // Missed ball past left edge (x < 0)
    if (breakoutBallX < 0.0f) {
      if (breakoutLives > 1) {
        breakoutLives--;
        queueRumble(70, 35, 22, 0, 0, 0, 0, 2); // Life lost jolt
        serveBreakoutBall();
      } else {
        breakoutLives = 0;
        breakoutGameOver = true;
        gameOverAnimMs = millis();
        queueRumble(95, 50, 40, 0, 0, 0, 0, 3); // Game Over heavy thud
      }
    }
  }

  void renderBreakoutOverlay() {
    if (breakoutGameOver && (millis() - gameOverAnimMs >= 1000)) {
      renderScrollingGameOver(breakoutScore);
      return;
    }
    clearMatrix();

    // Draw Paddle at x = 0 (Cyan, or Red flash on Game Over)
    uint32_t padCol = breakoutGameOver ? RGBW32(255, 20, 0, 0) : RGBW32(0, 230, 255, 0);
    for (uint8_t i = 0; i < BREAKOUT_PADDLE_H; i++) {
      setMatrixPixel(0, breakoutPaddleY + i, padCol);
    }

    // Draw 6 columns of rainbow bricks at x = 25..30
    static const uint32_t BRICK_COLS[BREAKOUT_COLS] = {
      RGBW32(0, 230, 60, 0),    // Green
      RGBW32(180, 255, 0, 0),   // Lime
      RGBW32(255, 210, 0, 0),   // Yellow
      RGBW32(255, 110, 0, 0),   // Orange
      RGBW32(255, 25, 50, 0),   // Red
      RGBW32(190, 0, 255, 0)    // Purple
    };

    for (uint8_t c = 0; c < BREAKOUT_COLS; c++) {
      for (uint8_t r = 0; r < BREAKOUT_ROWS; r++) {
        if (breakoutBricks[c] & (1 << r)) {
          setMatrixPixel(25 + c, r, BRICK_COLS[c]);
        }
      }
    }

    // Draw Ball
    if (!breakoutGameOver) {
      uint8_t bx = constrain((int)(breakoutBallX + 0.5f), 0, MATRIX_W - 1);
      uint8_t by = constrain((int)(breakoutBallY + 0.5f), 0, MATRIX_H - 1);
      setMatrixPixel(bx, by, RGBW32(255, 255, 255, 0));
    }
  }

  // =========================================================================
  // 5. Frogger Game Logic (32x8 Horizontal Highway + River + 4 Lily Pads)
  // =========================================================================
  static int8_t froggerHomeIndexAt(int8_t x) {
    // 4 Home Lily Pads (each 2px wide): [3..4], [11..12], [19..20], [27..28]
    static const int8_t HOME_X[FROGGER_HOME_COUNT] = {3, 11, 19, 27};
    for (uint8_t i = 0; i < FROGGER_HOME_COUNT; i++) {
      if (x >= HOME_X[i] && x <= HOME_X[i] + 1) return (int8_t)i;
    }
    return -1;
  }

  static int8_t froggerLaneDir(uint8_t row) {
    switch (row) {
      case 1: return  1; // River 3: fast logs ->
      case 2: return -1; // River 2: medium logs <-
      case 3: return  1; // River 1: long logs ->
      case 5: return -1; // Highway 2: fast cars <-
      case 6: return  1; // Highway 1: trucks/cars ->
      default: return 0;
    }
  }

  uint16_t froggerLaneIntervalMs(uint8_t row) const {
    uint16_t base = 360;
    switch (row) {
      case 1: base = 240; break;
      case 2: base = 300; break;
      case 3: base = 370; break;
      case 5: base = 210; break;
      case 6: base = 310; break;
      default: return 1000;
    }
    uint16_t speedup = (uint16_t)min((int)130, (int)((froggerLevel - 1) * 28));
    return (base > speedup + 95) ? (uint16_t)(base - speedup) : (uint16_t)95;
  }

  void initFroggerLanes() {
    uint32_t now = millis();
    for (uint8_t r = 0; r < MATRIX_H; r++) {
      froggerLanes[r] = 0;
      froggerLaneLastMs[r] = now;
    }
    // River logs (1 = log, 0 = water): generous spacing, 32-bit wrap
    // Row 1: 4 logs of length 3
    froggerLanes[1] = 0x00000007u | (0x00000007u << 8) | (0x00000007u << 16) | (0x00000007u << 24);
    // Row 2: 3 logs of length 4
    froggerLanes[2] = (0x0000000Fu << 2) | (0x0000000Fu << 13) | (0x0000000Fu << 24);
    // Row 3: 3 long logs of length 5
    froggerLanes[3] = (0x0000001Fu << 0) | (0x0000001Fu << 11) | (0x0000001Fu << 22);
    // Highway cars (1 = vehicle, 0 = open asphalt)
    // Row 5: 4 fast 2px sports cars
    froggerLanes[5] = (0x00000003u << 3) | (0x00000003u << 11) | (0x00000003u << 19) | (0x00000003u << 27);
    // Row 6: 3 trucks (3px)
    froggerLanes[6] = (0x00000007u << 1) | (0x00000007u << 12) | (0x00000007u << 23);
  }

  void respawnFrog() {
    frogX = 15;
    frogY = 7;
    froggerMinY = 7;
  }

  void resetFroggerGame() {
    flushHighScoresIfDirty();
    newRecordThisRun = false;
    froggerLives = 3;
    froggerLevel = 1;
    froggerScore = 0;
    froggerPaused = false;
    froggerGameOver = false;
    froggerSplashUntilMs = 0;
    for (uint8_t i = 0; i < FROGGER_HOME_COUNT; i++) froggerHomes[i] = false;
    initFroggerLanes();
    respawnFrog();
    lastFroggerMoveMs = millis();
  }

  void froggerLoseLife() {
    if (froggerLives > 1) {
      froggerLives--;
      froggerSplashUntilMs = millis() + 600;
      queueRumble(85, 55, 28, 0, 0, 0, 0, 3); // Car squash / river splash jolt
      respawnFrog();
    } else {
      froggerLives = 0;
      froggerGameOver = true;
      gameOverAnimMs = millis();
      queueRumble(95, 60, 40, 0, 0, 0, 0, 3); // Game Over heavy thud
    }
  }

  void checkFroggerState() {
    if (froggerGameOver) return;
    if (frogX < 0 || frogX >= MATRIX_W) {
      froggerLoseLife();
      return;
    }
    if (frogY == 5 || frogY == 6) {
      // Highway: collision with vehicle
      if (froggerLanes[frogY] & (1u << (uint8_t)frogX)) {
        froggerLoseLife();
      }
    } else if (frogY >= 1 && frogY <= 3) {
      // River: must stand on a log
      if ((froggerLanes[frogY] & (1u << (uint8_t)frogX)) == 0) {
        froggerLoseLife();
      }
    } else if (frogY == 0) {
      // Goal Bank: must land in an unoccupied lily pad bay
      int8_t idx = froggerHomeIndexAt(frogX);
      if (idx < 0 || froggerHomes[idx]) {
        froggerLoseLife();
      } else {
        froggerHomes[idx] = true;
        froggerScore += 50;
        bool allFull = true;
        for (uint8_t i = 0; i < FROGGER_HOME_COUNT; i++) {
          if (!froggerHomes[i]) { allFull = false; break; }
        }
        if (allFull) {
          froggerScore += 150;
          froggerLevel++;
          for (uint8_t i = 0; i < FROGGER_HOME_COUNT; i++) froggerHomes[i] = false;
          queueRumble(75, 95, 14, 45, 45, 7, 1, 3); // All 4 Lily Pads wave victory surge!
        } else {
          queueRumble(40, 75, 10, 0, 0, 5, 1, 2); // Safe Lily Pad double-tap chime
        }
        updateHighScore(froggerScore, froggerHighScore);
        respawnFrog();
      }
    }
  }

  void moveFrog(int8_t dx, int8_t dy) {
    if (activeMode != MODE_FROGGER || froggerPaused || froggerGameOver) return;
    if (millis() < froggerSplashUntilMs) return;

    int8_t nx = constrain((int)(frogX + dx), 0, MATRIX_W - 1);
    int8_t ny = constrain((int)(frogY + dy), 0, MATRIX_H - 1);
    if (nx == frogX && ny == frogY) return;

    frogX = nx;
    frogY = ny;
    if (frogY < froggerMinY) {
      froggerMinY = frogY;
      froggerScore += 10;
      updateHighScore(froggerScore, froggerHighScore);
    }
    checkFroggerState();
  }

  void stepFroggerGame() {
    if (activeMode != MODE_FROGGER || froggerPaused || froggerGameOver) return;

    uint32_t now = millis();
    for (uint8_t r = 1; r <= 6; r++) {
      int8_t dir = froggerLaneDir(r);
      if (dir == 0) continue;
      if (now - froggerLaneLastMs[r] >= froggerLaneIntervalMs(r)) {
        froggerLaneLastMs[r] = now;
        if (dir > 0) {
          froggerLanes[r] = (froggerLanes[r] << 1) | (froggerLanes[r] >> 31);
        } else {
          froggerLanes[r] = (froggerLanes[r] >> 1) | ((froggerLanes[r] & 1u) << 31);
        }
        // Carry the frog when riding a river log
        if (frogY == (int8_t)r && r >= 1 && r <= 3) {
          frogX += dir;
        }
      }
    }
    if (now >= froggerSplashUntilMs) {
      checkFroggerState();
    }
  }

  void renderFroggerOverlay() {
    if (froggerGameOver && (millis() - gameOverAnimMs >= 1000)) {
      renderScrollingGameOver(froggerScore);
      return;
    }
    clearMatrix();

    // Row 7: Safe Start Grass Bank & Row 4: Safe Middle Median
    for (uint8_t x = 0; x < MATRIX_W; x++) {
      setMatrixPixel(x, 7, RGBW32(0, 26, 8, 0));
      setMatrixPixel(x, 4, RGBW32(20, 12, 32, 0));
    }

    // Row 0: Goal Bank (deep hedge/water + 4 Lily Pads)
    for (uint8_t x = 0; x < MATRIX_W; x++) {
      int8_t hIdx = froggerHomeIndexAt((int8_t)x);
      if (hIdx >= 0) {
        uint32_t padCol = froggerHomes[hIdx] ? RGBW32(100, 255, 60, 0) : RGBW32(0, 75, 55, 0);
        setMatrixPixel(x, 0, padCol);
      } else {
        setMatrixPixel(x, 0, RGBW32(0, 10, 35, 0));
      }
    }

    // Rows 1..3: River Water + Floating Amber/Brown Logs
    for (uint8_t r = 1; r <= 3; r++) {
      for (uint8_t x = 0; x < MATRIX_W; x++) {
        if (froggerLanes[r] & (1u << x)) {
          setMatrixPixel(x, r, RGBW32(180, 95, 20, 0));
        } else {
          setMatrixPixel(x, r, RGBW32(0, 18, 65, 0));
        }
      }
    }

    // Rows 5..6: Highway Vehicles
    for (uint8_t x = 0; x < MATRIX_W; x++) {
      if (froggerLanes[5] & (1u << x)) setMatrixPixel(x, 5, RGBW32(255, 190, 0, 0));
      if (froggerLanes[6] & (1u << x)) setMatrixPixel(x, 6, RGBW32(240, 25, 45, 0));
    }

    // Frog Pixel (bright neon lime, blinks red during splash/death recovery)
    if (!froggerGameOver && frogX >= 0 && frogX < MATRIX_W && frogY >= 0 && frogY < MATRIX_H) {
      uint32_t frogCol = RGBW32(60, 255, 70, 0);
      if (froggerPaused) {
        frogCol = RGBW32(255, 190, 0, 0);
      } else if (millis() < froggerSplashUntilMs) {
        frogCol = ((millis() / 100) % 2 == 0) ? RGBW32(255, 30, 30, 0) : RGBW32(255, 255, 255, 0);
      }
      setMatrixPixel((uint8_t)frogX, (uint8_t)frogY, frogCol);
    }
  }

  // =========================================================================
  // 6. Starfighter Game Logic (Original 32x8 Horizontal Neon Space Shooter)
  // =========================================================================
  void spawnSfSpark(int8_t x, int8_t y) {
    for (uint8_t i = 0; i < MAX_SF_SPARKS; i++) {
      if (!sfSparks[i].active) {
        sfSparks[i].active = true;
        sfSparks[i].x = constrain((int)x, 0, MATRIX_W - 1);
        sfSparks[i].y = constrain((int)y, 0, MATRIX_H - 1);
        sfSparks[i].ttl = 4;
        return;
      }
    }
  }

  void resetStarfighterGame() {
    flushHighScoresIfDirty();
    newRecordThisRun = false;
    sfShipX = 2;
    sfShipY = 3;
    sfLives = 3;
    sfBombs = 1;
    sfWave = 1;
    sfKills = 0;
    sfScore = 0;
    sfPaused = false;
    sfGameOver = false;
    sfInvulnUntilMs = 0;
    sfBombFlashUntilMs = 0;
    for (uint8_t i = 0; i < MAX_SF_BULLETS; i++) sfBullets[i].active = false;
    for (uint8_t i = 0; i < MAX_SF_ENEMIES; i++) sfEnemies[i].active = false;
    for (uint8_t i = 0; i < MAX_SF_SPARKS;  i++) sfSparks[i].active = false;
    for (uint8_t i = 0; i < MAX_SF_STARS; i++) {
      sfStars[i].x = (float)random(0, MATRIX_W);
      sfStars[i].y = (int8_t)random(0, MATRIX_H);
      sfStars[i].speed = 0.15f + (i % 3) * 0.12f;
    }
    uint32_t now = millis();
    lastSfStepMs = now;
    lastSfMoveMs = now;
    lastSfFireMs = 0;
    lastSfSpawnMs = now;
  }

  bool fireStarfighterLaser() {
    if (activeMode != MODE_STARFIGHTER || sfPaused || sfGameOver) return false;
    uint32_t now = millis();
    if (lastSfFireMs != 0 && (now - lastSfFireMs < 150)) return false;
    for (uint8_t i = 0; i < MAX_SF_BULLETS; i++) {
      if (!sfBullets[i].active) {
        sfBullets[i].active = true;
        sfBullets[i].x = (float)(sfShipX + 1);
        sfBullets[i].y = sfShipY;
        lastSfFireMs = now;
        queueRumble(0, 15, 4, 0, 40, 0, 0, 1); // Snappy RT impulse trigger laser recoil
        return true;
      }
    }
    return false;
  }

  bool triggerStarfighterBomb() {
    if (activeMode != MODE_STARFIGHTER || sfPaused || sfGameOver || sfBombs == 0) return false;
    sfBombs--;
    sfBombFlashUntilMs = millis() + 360;
    for (uint8_t i = 0; i < MAX_SF_ENEMIES; i++) {
      if (sfEnemies[i].active) {
        spawnSfSpark((int8_t)(sfEnemies[i].x + 0.5f), (int8_t)(sfEnemies[i].y + 0.5f));
        sfEnemies[i].active = false;
        sfScore += 10;
        sfKills++;
      }
    }
    sfWave = (uint8_t)(1 + (sfKills / 10));
    updateHighScore(sfScore, sfHighScore);
    queueRumble(100, 100, 32, 80, 80, 0, 0, 3); // Massive EMP Shockwave!
    return true;
  }

  void spawnStarfighterEnemy() {
    for (uint8_t i = 0; i < MAX_SF_ENEMIES; i++) {
      if (!sfEnemies[i].active) {
        uint8_t roll = (uint8_t)random(0, 100);
        uint8_t etype = 0;
        if (sfWave >= 2 && roll >= 72) etype = 2;      // Armored Cruiser (2 HP)
        else if (roll >= 42) etype = 1;                // Sine/Diagonal Weaver (1 HP)

        float waveBoost = min(0.35f, (sfWave - 1) * 0.05f);
        sfEnemies[i].active = true;
        sfEnemies[i].type = etype;
        sfEnemies[i].x = (float)(MATRIX_W - 1);
        sfEnemies[i].y = (float)random(0, MATRIX_H);
        sfEnemies[i].hitFlash = 0;
        if (etype == 0) {
          sfEnemies[i].vx = -(0.42f + waveBoost);
          sfEnemies[i].vy = 0.0f;
          sfEnemies[i].hp = 1;
        } else if (etype == 1) {
          sfEnemies[i].vx = -(0.34f + waveBoost * 0.8f);
          sfEnemies[i].vy = (random(0, 2) == 0) ? 0.28f : -0.28f;
          sfEnemies[i].hp = 1;
        } else {
          sfEnemies[i].vx = -(0.24f + waveBoost * 0.6f);
          sfEnemies[i].vy = 0.0f;
          sfEnemies[i].hp = 2;
        }
        return;
      }
    }
  }

  void stepStarfighterGame() {
    if (activeMode != MODE_STARFIGHTER || sfPaused || sfGameOver) return;
    uint32_t now = millis();

    // 1. Scroll parallax stars
    for (uint8_t i = 0; i < MAX_SF_STARS; i++) {
      sfStars[i].x -= sfStars[i].speed;
      if (sfStars[i].x < 0.0f) {
        sfStars[i].x = (float)(MATRIX_W - 1);
        sfStars[i].y = (int8_t)random(0, MATRIX_H);
      }
    }

    // 2. Decay explosion sparks
    for (uint8_t i = 0; i < MAX_SF_SPARKS; i++) {
      if (sfSparks[i].active) {
        if (sfSparks[i].ttl > 1) sfSparks[i].ttl--;
        else sfSparks[i].active = false;
      }
    }

    // 3. Advance lasers & check laser -> enemy collisions
    for (uint8_t b = 0; b < MAX_SF_BULLETS; b++) {
      if (!sfBullets[b].active) continue;
      float prevX = sfBullets[b].x;
      sfBullets[b].x += 1.25f;
      if (sfBullets[b].x >= (float)MATRIX_W) {
        sfBullets[b].active = false;
        continue;
      }
      for (uint8_t e = 0; e < MAX_SF_ENEMIES; e++) {
        if (!sfEnemies[e].active) continue;
        int8_t ey = constrain((int)(sfEnemies[e].y + 0.5f), 0, MATRIX_H - 1);
        if (ey == sfBullets[b].y && sfEnemies[e].x >= (prevX - 0.6f) && sfEnemies[e].x <= (sfBullets[b].x + 0.6f)) {
          sfBullets[b].active = false;
          if (sfEnemies[e].hp > 1) {
            sfEnemies[e].hp--;
            sfEnemies[e].hitFlash = 3;
            queueRumble(20, 40, 6, 0, 0, 0, 0, 1); // Armor crack clang
          } else {
            spawnSfSpark((int8_t)(sfEnemies[e].x + 0.5f), ey);
            uint8_t etype = sfEnemies[e].type;
            uint16_t pts = (etype == 2) ? 25 : ((etype == 1) ? 15 : 10);
            sfEnemies[e].active = false;
            sfScore += pts;
            sfKills++;
            if (sfKills % 15 == 0 && sfBombs < 3) sfBombs++;
            sfWave = (uint8_t)(1 + (sfKills / 10));
            updateHighScore(sfScore, sfHighScore);
            if (etype == 2) queueRumble(60, 85, 14, 0, 0, 0, 0, 2); // Heavy Cruiser blast
            else queueRumble(35, 65, 9, 0, 0, 0, 0, 2);             // Scout / Weaver pop
          }
          break;
        }
      }
    }

    // 4. Advance enemies & check ship collision
    for (uint8_t e = 0; e < MAX_SF_ENEMIES; e++) {
      if (!sfEnemies[e].active) continue;
      if (sfEnemies[e].hitFlash > 0) sfEnemies[e].hitFlash--;
      sfEnemies[e].x += sfEnemies[e].vx;
      sfEnemies[e].y += sfEnemies[e].vy;
      if (sfEnemies[e].y <= 0.0f) {
        sfEnemies[e].y = 0.0f;
        sfEnemies[e].vy = fabs(sfEnemies[e].vy);
      } else if (sfEnemies[e].y >= (float)(MATRIX_H - 1)) {
        sfEnemies[e].y = (float)(MATRIX_H - 1);
        sfEnemies[e].vy = -fabs(sfEnemies[e].vy);
      }

      if (sfEnemies[e].x < 0.0f) {
        sfEnemies[e].active = false;
        continue;
      }

      int8_t ex = (int8_t)(sfEnemies[e].x + 0.5f);
      int8_t ey = constrain((int)(sfEnemies[e].y + 0.5f), 0, MATRIX_H - 1);
      bool hitShip = (ey == sfShipY && (ex == sfShipX || ex == (sfShipX - 1)));
      if (hitShip) {
        spawnSfSpark(ex, ey);
        sfEnemies[e].active = false;
        if (now >= sfInvulnUntilMs) {
          if (sfLives > 1) {
            sfLives--;
            sfInvulnUntilMs = now + 1400;
            queueRumble(80, 50, 22, 40, 40, 0, 0, 3); // Shield hull impact
          } else {
            sfLives = 0;
            sfGameOver = true;
            gameOverAnimMs = now;
            queueRumble(100, 60, 45, 0, 0, 0, 0, 3); // Ship destroyed Game Over
            return;
          }
        }
      }
    }

    // 5. Spawn new enemies based on wave cadence
    uint16_t spawnInterval = (uint16_t)max(340, 1050 - (int)((sfWave - 1) * 95));
    if (now - lastSfSpawnMs >= spawnInterval) {
      lastSfSpawnMs = now;
      spawnStarfighterEnemy();
    }
  }

  void renderStarfighterOverlay() {
    if (sfGameOver && (millis() - gameOverAnimMs >= 1000)) {
      renderScrollingGameOver(sfScore);
      return;
    }
    clearMatrix();
    uint32_t now = millis();

    // Parallax Starfield
    for (uint8_t i = 0; i < MAX_SF_STARS; i++) {
      uint8_t sx = constrain((int)(sfStars[i].x + 0.5f), 0, MATRIX_W - 1);
      setMatrixPixel(sx, (uint8_t)sfStars[i].y, RGBW32(18, 22, 34, 0));
    }

    // Overdrive EMP Shockwave flash
    if (now < sfBombFlashUntilMs) {
      uint32_t elapsed = 360 - (sfBombFlashUntilMs - now);
      uint8_t waveX = (uint8_t)min((int)(MATRIX_W - 1), (int)((elapsed * MATRIX_W) / 360));
      for (uint8_t y = 0; y < MATRIX_H; y++) {
        setMatrixPixel(waveX, y, RGBW32(140, 255, 255, 0));
        if (waveX > 0) setMatrixPixel((uint8_t)(waveX - 1), y, RGBW32(0, 120, 220, 0));
      }
    }

    // Enemies
    for (uint8_t i = 0; i < MAX_SF_ENEMIES; i++) {
      if (!sfEnemies[i].active) continue;
      uint8_t ex = constrain((int)(sfEnemies[i].x + 0.5f), 0, MATRIX_W - 1);
      uint8_t ey = constrain((int)(sfEnemies[i].y + 0.5f), 0, MATRIX_H - 1);
      uint32_t ecol;
      if (sfEnemies[i].hitFlash > 0) {
        ecol = RGBW32(255, 255, 255, 0);
      } else if (sfEnemies[i].type == 2) {
        ecol = RGBW32(255, 115, 0, 0);   // Armored Cruiser (Orange)
      } else if (sfEnemies[i].type == 1) {
        ecol = RGBW32(210, 30, 255, 0);  // Weaver (Electric Purple)
      } else {
        ecol = RGBW32(255, 20, 50, 0);   // Scout (Crimson)
      }
      setMatrixPixel(ex, ey, ecol);
    }

    // Lasers
    for (uint8_t i = 0; i < MAX_SF_BULLETS; i++) {
      if (!sfBullets[i].active) continue;
      uint8_t bx = constrain((int)(sfBullets[i].x + 0.5f), 0, MATRIX_W - 1);
      setMatrixPixel(bx, (uint8_t)sfBullets[i].y, RGBW32(255, 245, 70, 0));
    }

    // Explosion Sparks
    for (uint8_t i = 0; i < MAX_SF_SPARKS; i++) {
      if (!sfSparks[i].active) continue;
      uint32_t scol = (sfSparks[i].ttl >= 3) ? RGBW32(255, 220, 80, 0) : RGBW32(255, 65, 10, 0);
      setMatrixPixel((uint8_t)sfSparks[i].x, (uint8_t)sfSparks[i].y, scol);
    }

    // Player Starfighter (2-pixel craft: thruster tail + bright cyan/white nose)
    bool showShip = !sfGameOver && (now >= sfInvulnUntilMs || ((now / 90) % 2 == 0));
    if (showShip) {
      uint32_t noseCol = sfPaused ? RGBW32(255, 180, 0, 0) : RGBW32(210, 255, 255, 0);
      uint8_t thrust = beatsin8_t(210, 90, 255);
      uint32_t tailCol = RGBW32(0, thrust, 255, 0);
      setMatrixPixel((uint8_t)sfShipX, (uint8_t)sfShipY, noseCol);
      if (sfShipX > 0) setMatrixPixel((uint8_t)(sfShipX - 1), (uint8_t)sfShipY, tailCol);
    }
  }

  // =========================================================================
  // 7. Geometry Dash Game Logic (Procedural 32x8 Runner + Landing Ripples)
  // =========================================================================
  void spawnDashRipple(float originX, int8_t surfaceY) {
    // Pick an inactive slot, or recycle the oldest (largest radius) ripple
    uint8_t slot = 0;
    float maxRad = -1.0f;
    for (uint8_t i = 0; i < MAX_DASH_RIPPLES; i++) {
      if (!dashRipples[i].active) {
        slot = i;
        break;
      }
      if (dashRipples[i].radius > maxRad) {
        maxRad = dashRipples[i].radius;
        slot = i;
      }
    }
    dashRipples[slot].active = true;
    dashRipples[slot].originX = originX;
    dashRipples[slot].surfaceY = surfaceY;
    dashRipples[slot].radius = 0.0f;
    dashRipples[slot].hue = dashRippleHue;
    dashRippleHue = (uint8_t)(dashRippleHue + 47);
  }

  void generateNextDashCol(uint8_t& outSolid, uint8_t& outSpike) {
    outSolid = (1u << 7); // Default solid floor on row 7
    outSpike = 0;

    if (dashSafeCols > 0) {
      dashSafeCols--;
      return;
    }

    if (dashPatternLeft == 0) {
      // Pick a new procedurally generated obstacle/platform chunk
      dashPattern = (uint8_t)random(0, 6);
      switch (dashPattern) {
        case 0: dashPatternLeft = 1; break; // Single floor spike
        case 1: dashPatternLeft = 5; break; // Elevated platform (y=5) over spikes
        case 2: dashPatternLeft = 8; break; // Two-tier Neon Staircase (y=5 -> y=3)
        case 3: dashPatternLeft = 2; break; // Pit jump (floor gap)
        case 4: dashPatternLeft = 7; break; // Long platform (y=5) with mid-spike hop
        default: dashPatternLeft = 6; break; // Floating double-hop platforms (y=5 then y=4)
      }
    }

    uint8_t idx = dashPatternLeft;
    dashPatternLeft--;

    switch (dashPattern) {
      case 0: // Single floor spike (or double at higher score)
        outSpike = (1u << 6);
        break;

      case 1: // Platform at y=5 over floor spikes
        outSolid = (1u << 7) | (1u << 5);
        if (idx >= 2 && idx <= 4) outSpike = (1u << 6);
        break;

      case 2: // 2-Tier Staircase: cols 8..6 = y=5, col 5 = gap, cols 4..1 = y=3
        if (idx >= 6) {
          outSolid = (1u << 7) | (1u << 5);
        } else if (idx == 5) {
          outSolid = (1u << 7);
          outSpike = (1u << 6);
        } else {
          outSolid = (1u << 7) | (1u << 3);
        }
        break;

      case 3: // Floor Pit Gap (no floor on row 7!)
        outSolid = 0;
        break;

      case 4: // Elevated Platform (y=5) with a spike in the middle to hop over
        outSolid = (1u << 7) | (1u << 5);
        if (idx == 4) outSpike = (1u << 4);
        break;

      default: // Floating platform at y=5 (3 cols), 1 col gap, platform at y=4 (2 cols)
        if (idx >= 4) {
          outSolid = (1u << 7) | (1u << 5);
        } else if (idx == 3) {
          outSolid = (1u << 7);
        } else {
          outSolid = (1u << 7) | (1u << 4);
        }
        break;
    }

    if (dashPatternLeft == 0) {
      // Guarantee generous safe landing/run-up spacing before next procedural chunk
      dashSafeCols = (uint8_t)random(4, 7);
    }
  }

  void resetGeoDashGame() {
    flushHighScoresIfDirty();
    newRecordThisRun = false;
    for (uint8_t x = 0; x < MATRIX_W; x++) {
      dashSolid[x] = (1u << 7);
      dashSpike[x] = 0;
    }
    // Pre-populate a welcome platform ahead so players see ripples immediately!
    for (uint8_t x = 18; x <= 23; x++) {
      dashSolid[x] |= (1u << 5);
    }
    dashSpike[20] = (1u << 6);
    dashSpike[21] = (1u << 6);

    dashY = 6.0f;
    dashVY = 0.0f;
    dashOnGround = true;
    dashJumpHeld = false;
    dashJumpQueued = false;
    dashCoyoteTicks = 2;
    dashScrollAccum = 0.0f;
    dashSpeed = 0.48f;
    dashPattern = 0;
    dashPatternLeft = 0;
    dashSafeCols = 3;
    dashLevel = 1;
    dashScore = 0;
    dashPaused = false;
    dashGameOver = false;
    for (uint8_t i = 0; i < MAX_DASH_RIPPLES; i++) dashRipples[i].active = false;
    lastDashStepMs = millis();
  }

  void triggerGeoDashJump() {
    if (activeMode != MODE_GEODASH || dashPaused || dashGameOver) return;
    if (dashOnGround || dashCoyoteTicks > 0) {
      dashVY = -1.15f;
      dashOnGround = false;
      dashCoyoteTicks = 0;
      dashJumpQueued = false;
    } else {
      dashJumpQueued = true; // Buffer jump slightly before landing
    }
  }

  void stepGeoDashGame() {
    if (activeMode != MODE_GEODASH || dashPaused || dashGameOver) return;

    // 1. Scroll procedural world right-to-left
    dashSpeed = min(0.76f, 0.48f + (dashScore * 0.0012f));
    dashScrollAccum += dashSpeed;
    uint8_t scrolledCols = 0;
    while (dashScrollAccum >= 1.0f) {
      dashScrollAccum -= 1.0f;
      scrolledCols++;
      for (uint8_t x = 0; x < MATRIX_W - 1; x++) {
        dashSolid[x] = dashSolid[x + 1];
        dashSpike[x] = dashSpike[x + 1];
      }
      uint8_t ns = 0, nsp = 0;
      generateNextDashCol(ns, nsp);
      dashSolid[MATRIX_W - 1] = ns;
      dashSpike[MATRIX_W - 1] = nsp;
      dashScore++;
      uint8_t newLv = (uint8_t)(1 + (dashScore / 50));
      if (newLv > dashLevel) {
        dashLevel = newLv;
        queueRumble(35, 65, 8, 25, 25, 5, 1, 2); // Level-up double-pulse
      }
      updateHighScore(dashScore, dashHighScore);
    }

    // 2. Advance & scroll active platform ripples
    for (uint8_t i = 0; i < MAX_DASH_RIPPLES; i++) {
      if (!dashRipples[i].active) continue;
      dashRipples[i].originX -= (float)scrolledCols;
      dashRipples[i].radius += 0.90f;
      if (dashRipples[i].radius > 11.5f || (dashRipples[i].originX + dashRipples[i].radius) < -1.0f) {
        dashRipples[i].active = false;
      }
    }

    // 3. Apply buffered or held jump (tap = short hop, long press = high jump)
    if ((dashJumpHeld || dashJumpQueued) && (dashOnGround || dashCoyoteTicks > 0)) {
      dashVY = -1.15f;
      dashOnGround = false;
      dashCoyoteTicks = 0;
      dashJumpQueued = false;
    }

    // 4. Variable-height vertical physics & platform/floor landing detection
    bool wasOnGround = dashOnGround;
    float prevY = dashY;
    float gravity = (dashVY < 0.0f) ? (dashJumpHeld ? 0.15f : 0.34f) : 0.26f;
    dashVY += gravity;
    if (dashVY > 1.35f) dashVY = 1.35f;
    dashY += dashVY;
    if (dashY < 0.0f) {
      dashY = 0.0f;
      if (dashVY < 0.0f) dashVY = 0.0f;
    }

    dashOnGround = false;
    if (dashVY >= 0.0f) {
      int8_t startRow = constrain((int)floor(prevY) + 1, 1, MATRIX_H - 1);
      int8_t endRow   = constrain((int)floor(dashY) + 1, 1, MATRIX_H - 1);
      for (int8_t r = startRow; r <= endRow; r++) {
        if (dashSolid[DASH_PLAYER_X] & (1u << r)) {
          // Land cleanly on top of row r (player occupies row r - 1)
          if (dashY >= (float)(r - 1)) {
            dashY = (float)(r - 1);
            dashVY = 0.0f;
            dashOnGround = true;
            dashCoyoteTicks = 2;
            if (!wasOnGround) {
              // Propagate neon ripple wave across the landed platform/floor + crisp landing thump!
              spawnDashRipple((float)DASH_PLAYER_X, r);
              queueRumble(30, 45, 6, 0, 0, 0, 0, 1);
            }
            break;
          }
        }
      }
    }

    if (!dashOnGround && dashCoyoteTicks > 0) {
      dashCoyoteTicks--;
    }

    // 5. Hazard checks: pit fall, horizontal block collision, or spike collision
    if (dashY > 6.55f) {
      dashGameOver = true;
      gameOverAnimMs = millis();
      queueRumble(95, 60, 38, 0, 0, 0, 0, 3);
      return;
    }

    int8_t py = constrain((int)(dashY + 0.45f), 0, MATRIX_H - 1);
    if ((dashSolid[DASH_PLAYER_X] & (1u << py)) || (dashSpike[DASH_PLAYER_X] & (1u << py))) {
      dashGameOver = true;
      gameOverAnimMs = millis();
      queueRumble(95, 60, 38, 0, 0, 0, 0, 3);
      return;
    }
  }

  void renderGeoDashOverlay() {
    if (dashGameOver && (millis() - gameOverAnimMs >= 1000)) {
      renderScrollingGameOver(dashScore);
      return;
    }

    // Level-based atmospheric background themes (subtle so cube, spikes & ripples pop)
    static const uint8_t LEVEL_BG[6][3] = {
      {  4, 10, 34 }, // Level 1: Deep Electric Blue
      { 24,  4, 34 }, // Level 2: Synthwave Purple
      {  3, 24, 14 }, // Level 3: Emerald Cyber
      { 30,  5, 10 }, // Level 4: Crimson Sunset
      { 28, 16,  3 }, // Level 5: Golden Amber
      {  3, 22, 30 }  // Level 6: Teal Abyss
    };
    uint8_t themeIdx = (uint8_t)((dashLevel > 0 ? (dashLevel - 1) : 0) % 6);
    uint8_t bgR = LEVEL_BG[themeIdx][0];
    uint8_t bgG = LEVEL_BG[themeIdx][1];
    uint8_t bgB = LEVEL_BG[themeIdx][2];

    // 1. Render level-colored background, floor/platforms, and platform-only landing ripples
    for (uint8_t x = 0; x < MATRIX_W; x++) {
      for (uint8_t y = 0; y < MATRIX_H; y++) {
        uint8_t pr = bgR;
        uint8_t pg = bgG;
        uint8_t pb = bgB;

        if (dashSolid[x] & (1u << y)) {
          if (y == 7) {
            // Distinct bright floor strip tinted with the level theme
            pr = (uint8_t)min(255, (int)bgR + 28);
            pg = (uint8_t)min(255, (int)bgG + 40);
            pb = (uint8_t)min(255, (int)bgB + 78);
          } else {
            // Crisp elevated platforms
            pr = 0;
            pg = 125;
            pb = 175;
          }

          // Propagate landing ripple strictly along the landed platform/floor row
          for (uint8_t ri = 0; ri < MAX_DASH_RIPPLES; ri++) {
            if (!dashRipples[ri].active || dashRipples[ri].surfaceY != (int8_t)y) continue;
            float dist = fabs((float)x - dashRipples[ri].originX);
            float waveDelta = fabs(dist - dashRipples[ri].radius);
            if (waveDelta < 1.6f) {
              float falloff = max(0.0f, 1.0f - (dashRipples[ri].radius / 11.5f));
              float crest = (1.0f - (waveDelta / 1.6f)) * falloff;
              CRGB rc = CHSV(dashRipples[ri].hue, (waveDelta < 0.55f) ? 80 : 230, 255);
              pr = (uint8_t)min(255, (int)pr + (int)(rc.r * crest));
              pg = (uint8_t)min(255, (int)pg + (int)(rc.g * crest));
              pb = (uint8_t)min(255, (int)pb + (int)(rc.b * crest));
            }
          }
        }

        if (dashSpike[x] & (1u << y)) {
          uint8_t spPulse = beatsin8_t(150, 185, 255);
          pr = spPulse;
          pg = 15;
          pb = 30;
        }

        setMatrixPixel(x, y, RGBW32(pr, pg, pb, 0));
      }
    }

    // 2. Render crisp single-pixel Player Cube (no boost/trail effect)
    int8_t py = constrain((int)(dashY + 0.45f), 0, MATRIX_H - 1);
    if (dashGameOver) {
      bool flash = ((millis() - gameOverAnimMs) / 140) % 2 == 0;
      uint32_t c = flash ? RGBW32(255, 30, 0, 0) : RGBW32(255, 220, 60, 0);
      setMatrixPixel(DASH_PLAYER_X, (uint8_t)py, c);
      if (DASH_PLAYER_X > 0) setMatrixPixel(DASH_PLAYER_X - 1, (uint8_t)py, c);
      if (py > 0) setMatrixPixel(DASH_PLAYER_X, (uint8_t)(py - 1), c);
    } else {
      uint32_t cubeCol = dashPaused ? RGBW32(255, 180, 0, 0) : RGBW32(255, 255, 60, 0);
      setMatrixPixel(DASH_PLAYER_X, (uint8_t)py, cubeCol);
    }
  }

  // =========================================================================
  // 8. Classic Brick Racer Logic (4x3 Iconic LCD Brick Car on 32x8 Highway)
  // =========================================================================
  void drawBrickCar(int8_t baseX, uint8_t lane, uint32_t bodyCol, uint32_t wheelCol) {
    // Lane 0 occupies y=1..3, Lane 1 occupies y=4..6 (y=0 and y=7 are scrolling dashed borders)
    // Exact 4x3 rotated Brick Game car silhouette facing right:
    //   y+0: [x+0] . [x+2] .
    //   y+1:   . [x+1][x+2][x+3]
    //   y+2: [x+0] . [x+2] .
    int8_t y0 = (lane == 0) ? 1 : 4;
    static const int8_t DX[7] = { 0, 2, 1, 2, 3, 0, 2 };
    static const int8_t DY[7] = { 0, 0, 1, 1, 1, 2, 2 };
    static const bool IS_WHEEL[7] = { true, true, false, false, false, true, true };
    for (uint8_t i = 0; i < 7; i++) {
      int8_t px = baseX + DX[i];
      int8_t py = y0 + DY[i];
      if (px >= 0 && px < MATRIX_W && py >= 0 && py < MATRIX_H) {
        setMatrixPixel((uint8_t)px, (uint8_t)py, IS_WHEEL[i] ? wheelCol : bodyCol);
      }
    }
  }

  uint16_t racerStepIntervalMs() const {
    uint16_t base = (uint16_t)max(48, 138 - (int)((racerSpeedLevel - 1) * 10));
    return racerTurbo ? (uint16_t)max(28, (int)(base / 2)) : base;
  }

  void resetBrickRacerGame() {
    flushHighScoresIfDirty();
    newRecordThisRun = false;
    racerLane = 0;
    racerTurbo = false;
    racerScrollPhase = 0;
    racerSpeedLevel = 1;
    racerPassed = 0;
    racerScore = 0;
    racerPaused = false;
    racerGameOver = false;
    for (uint8_t i = 0; i < MAX_RACER_CARS; i++) racerCars[i].active = false;
    // Place first rival car cleanly ahead on the track
    racerCars[0].active = true;
    racerCars[0].x = 24;
    racerCars[0].lane = 1;
    racerCars[0].colorIdx = 0;
    racerCars[0].scored = false;
    lastRacerStepMs = millis();
  }

  void spawnRacerTraffic() {
    int8_t rightmostX = -10;
    for (uint8_t i = 0; i < MAX_RACER_CARS; i++) {
      if (racerCars[i].active && racerCars[i].x > rightmostX) {
        rightmostX = racerCars[i].x;
      }
    }
    // Guarantee at least 11 columns between spawns so lane-weaving is ALWAYS passable
    if (rightmostX > 20) return;

    for (uint8_t i = 0; i < MAX_RACER_CARS; i++) {
      if (!racerCars[i].active) {
        racerCars[i].active = true;
        racerCars[i].x = MATRIX_W;
        racerCars[i].lane = (uint8_t)random(0, 2);
        racerCars[i].colorIdx = (uint8_t)random(0, 3);
        racerCars[i].scored = false;
        return;
      }
    }
  }

  bool checkBrickRacerCollision() {
    // Player occupies x = [RACER_PLAYER_X .. RACER_PLAYER_X + 3] in racerLane
    for (uint8_t i = 0; i < MAX_RACER_CARS; i++) {
      if (!racerCars[i].active) continue;
      if (racerCars[i].lane == racerLane) {
        bool xOverlap = (racerCars[i].x <= (RACER_PLAYER_X + 3)) && ((racerCars[i].x + 3) >= RACER_PLAYER_X);
        if (xOverlap) return true;
      }
    }
    return false;
  }

  void stepBrickRacerGame() {
    if (activeMode != MODE_RACER || racerPaused || racerGameOver) return;

    racerScrollPhase = (uint8_t)((racerScrollPhase + 1) & 0x03);

    for (uint8_t i = 0; i < MAX_RACER_CARS; i++) {
      if (!racerCars[i].active) continue;
      racerCars[i].x--;
      // Score once the rival car passes behind the player car
      if (!racerCars[i].scored && (racerCars[i].x + 3) < RACER_PLAYER_X) {
        racerCars[i].scored = true;
        racerPassed++;
        racerScore += racerTurbo ? 20 : 10;
        uint8_t nextSpd = (uint8_t)min(10, 1 + (int)(racerPassed / 8));
        if (nextSpd > racerSpeedLevel) {
          racerSpeedLevel = nextSpd;
          queueRumble(45, 70, 9, 0, 50, 5, 1, 2); // Speed level-up engine rev!
        } else if (racerTurbo) {
          queueRumble(25, 45, 6, 0, 45, 0, 0, 1); // Nitro overtake whoosh
        } else {
          queueRumble(0, 30, 5, 0, 20, 0, 0, 1);  // Standard overtake tap
        }
        updateHighScore(racerScore, racerHighScore);
      }
      if (racerCars[i].x < -4) {
        racerCars[i].active = false;
      }
    }

    spawnRacerTraffic();

    if (checkBrickRacerCollision()) {
      racerGameOver = true;
      gameOverAnimMs = millis();
      queueRumble(100, 70, 42, 50, 50, 0, 0, 3); // Big car crash impact!
    }
  }

  void renderBrickRacerOverlay() {
    if (racerGameOver && (millis() - gameOverAnimMs >= 1100)) {
      renderScrollingGameOver(racerScore);
      return;
    }
    clearMatrix();

    // 1. Classic Brick Game scrolling dashed guardrails along y=0 and y=7 (3 ON, 1 OFF)
    for (uint8_t x = 0; x < MATRIX_W; x++) {
      if (((x + racerScrollPhase) & 0x03) != 0) {
        uint32_t borderCol = racerTurbo ? RGBW32(255, 220, 40, 0) : RGBW32(115, 130, 155, 0);
        setMatrixPixel(x, 0, borderCol);
        setMatrixPixel(x, 7, borderCol);
      }
    }

    // 2. Rival 4x3 Brick Traffic Cars
    static const uint32_t RIVAL_BODY[3]  = { RGBW32(255, 30, 35, 0),  RGBW32(255, 145, 0, 0), RGBW32(210, 40, 255, 0) };
    static const uint32_t RIVAL_WHEEL[3] = { RGBW32(200, 15, 15, 0),  RGBW32(210, 95, 0, 0),  RGBW32(145, 20, 210, 0) };
    for (uint8_t i = 0; i < MAX_RACER_CARS; i++) {
      if (!racerCars[i].active) continue;
      uint8_t ci = racerCars[i].colorIdx % 3;
      drawBrickCar(racerCars[i].x, racerCars[i].lane, RIVAL_BODY[ci], RIVAL_WHEEL[ci]);
    }

    // 3. Player 4x3 Brick Race Car (Electric Cyan/White + Nitro exhaust when Turbo held)
    if (racerGameOver) {
      bool flash = ((millis() - gameOverAnimMs) / 140) % 2 == 0;
      uint32_t boom = flash ? RGBW32(255, 20, 0, 0) : RGBW32(255, 230, 40, 0);
      int8_t y0 = (racerLane == 0) ? 1 : 4;
      setMatrixPixel(RACER_PLAYER_X + 1, (uint8_t)y0, boom);
      setMatrixPixel(RACER_PLAYER_X + 3, (uint8_t)y0, boom);
      setMatrixPixel(RACER_PLAYER_X + 2, (uint8_t)(y0 + 1), RGBW32(255, 255, 255, 0));
      setMatrixPixel(RACER_PLAYER_X + 1, (uint8_t)(y0 + 2), boom);
      setMatrixPixel(RACER_PLAYER_X + 3, (uint8_t)(y0 + 2), boom);
    } else {
      uint32_t pBody  = racerPaused ? RGBW32(255, 180, 0, 0) : RGBW32(210, 255, 255, 0);
      uint32_t pWheel = racerTurbo  ? RGBW32(255, 215, 0, 0) : RGBW32(0, 185, 255, 0);
      drawBrickCar(RACER_PLAYER_X, racerLane, pBody, pWheel);
      if (racerTurbo && !racerPaused) {
        int8_t midY = (racerLane == 0) ? 2 : 5;
        uint8_t flame = beatsin8_t(240, 120, 255);
        setMatrixPixel(RACER_PLAYER_X - 1, (uint8_t)midY, RGBW32(255, flame, 20, 0));
      }
    }
  }

  // --- BLE Callbacks ---
  class ClientCallbacks : public NimBLEClientCallbacks {
    void onConnect(NimBLEClient* client) override {
      client->updateConnParams(12, 24, 0, 60);
    }
    void onDisconnect(NimBLEClient* /*client*/) override {
      if (g_xboxUsermod) {
        g_xboxUsermod->onBleDisconnected();
      }
    }
    uint32_t onPassKeyRequest() override { return 0; }
    bool onConfirmPIN(uint32_t /*pin*/) override { return true; }
  };

  class AdvertisedCallbacks : public NimBLEAdvertisedDeviceCallbacks {
    void onResult(NimBLEAdvertisedDevice* advertisedDevice) override {
      if (!g_xboxUsermod) return;
      g_xboxUsermod->onDeviceFound(advertisedDevice);
    }
  };

  ClientCallbacks clientCbs;
  AdvertisedCallbacks advCbs;

  static void notifyCallback(NimBLERemoteCharacteristic* /*pChar*/, uint8_t* pData, size_t length, bool /*isNotify*/) {
    if (!g_xboxUsermod || length < 15) return;
    XboxBleReport rep = {32768, 32768, 32768, 32768, 0, 0, 0, 0, 0, 0};
    memcpy(&rep, pData, min(length, sizeof(XboxBleReport)));
    g_xboxUsermod->latestReport = rep;
    g_xboxUsermod->hasNewReport = true;
  }

  static void scanEndedCallback(NimBLEScanResults /*results*/) {
    if (g_xboxUsermod) {
      g_xboxUsermod->isScanning = false;
    }
  }

  bool isXboxController(NimBLEAdvertisedDevice* dev) {
    String name = dev->getName().c_str();
    name.toLowerCase();
    if (name.indexOf("xbox") >= 0) return true;
    if (dev->isAdvertisingService(SERVICE_HID_UUID) && dev->getAppearance() == 0x03C4) {
      return true;
    }
    return false;
  }

  void onDeviceFound(NimBLEAdvertisedDevice* dev) {
    String addr = dev->getAddress().toString().c_str();
    bool matchesTarget = (targetMac.length() > 0 && addr.equalsIgnoreCase(targetMac));
    bool matchesXbox = isXboxController(dev);

    if (!matchesTarget && !matchesXbox) return;

    bool seen = false;
    for (auto& p : discoveredPads) {
      if (p.address.equalsIgnoreCase(addr)) {
        p.rssi = dev->getRSSI();
        p.advCopy = *dev;
        p.hasAdv = true;
        if (dev->getName().length() > 0) p.name = dev->getName().c_str();
        seen = true;
        break;
      }
    }
    if (!seen && discoveredPads.size() < 8) {
      ScannedPad pad;
      pad.name = dev->getName().length() ? dev->getName().c_str() : "Xbox Wireless Controller";
      pad.address = addr;
      pad.rssi = dev->getRSSI();
      pad.advCopy = *dev;
      pad.hasAdv = true;
      discoveredPads.push_back(pad);
    }

    if (!connected && !shouldConnect && !isConnecting && (matchesTarget || (autoConnectAny && targetMac.length() == 0 && matchesXbox))) {
      NimBLEDevice::getScan()->stop();
      isScanning = false;
      if (targetDevice) delete targetDevice;
      targetDevice = new NimBLEAdvertisedDevice(*dev);
      shouldConnect = true;
    }
  }

  void onBleDisconnected() {
    connected = false;
    pRumbleChar = nullptr;
    hasPendingRumble = false;
    connectedName = "";
    connectedMac = "";
    hasNewReport = false;
  }

  void ensureBleInitialized() {
    if (bleInitialized) return;
    bleInitialized = true;
    // ESP32-S3 requires WiFi modem sleep (WIFI_PS_MIN_MODEM) enabled whenever both WiFi and BLE are active
    noWifiSleep = false;
    WiFi.setSleep(true);
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    NimBLEDevice::init("WLED-Xbox-Host");
    NimBLEDevice::setSecurityAuth(true, false, true);
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
    NimBLEDevice::setPower(ESP_PWR_LVL_P9);
  }

  void startScan(bool clearList = false) {
    if (!enabled || isScanning || isConnecting) return;
    ensureBleInitialized();
    if (clearList) discoveredPads.clear();

    NimBLEScan* pScan = NimBLEDevice::getScan();
    pScan->clearResults();
    pScan->setAdvertisedDeviceCallbacks(&advCbs, false);
    // Wi-Fi friendly 20% BLE scan duty cycle (20ms window / 100ms interval) so WLED App stays snappy
    pScan->setInterval(100);
    pScan->setWindow(20);
    pScan->setActiveScan(true);
    isScanning = true;
    lastScanAttemptMs = millis();
    pScan->start(scanDurationSec, scanEndedCallback, false);
  }

  static void bleConnectTask(void* param) {
    XboxBleUsermod* self = static_cast<XboxBleUsermod*>(param);
    if (self) {
      self->connectToController();
      self->isConnecting = false;
    }
    vTaskDelete(nullptr);
  }

  void launchConnectAsync() {
    if (isConnecting || !targetDevice) return;
    if (millis() - lastConnectAttemptMs < 3500) return;
    lastConnectAttemptMs = millis();
    isConnecting = true;
    if (xTaskCreatePinnedToCore(bleConnectTask, "xbox_ble_conn", 6144, this, 1, nullptr, 0) != pdPASS) {
      isConnecting = false;
    }
  }

  bool connectToController() {
    if (!targetDevice) return false;
    ensureBleInitialized();

    if (isScanning) {
      NimBLEDevice::getScan()->stop();
      isScanning = false;
    }

    // Reuse existing client or cleanly delete stale client (ESP32-S3 SDK has CONFIG_BT_NIMBLE_MAX_CONNECTIONS == 1!)
    pClient = NimBLEDevice::getClientByPeerAddress(targetDevice->getAddress());
    if (!pClient) {
      pClient = NimBLEDevice::getDisconnectedClient();
    }
    if (!pClient && NimBLEDevice::getClientListSize() >= NIMBLE_MAX_CONNECTIONS) {
      auto* clients = NimBLEDevice::getClientList();
      if (clients && !clients->empty()) {
        NimBLEClient* stale = clients->front();
        if (stale) {
          if (stale->isConnected()) stale->disconnect();
          NimBLEDevice::deleteClient(stale);
        }
      }
    }
    if (!pClient) {
      pClient = NimBLEDevice::createClient();
      if (!pClient) return false;
    }

    pClient->setClientCallbacks(&clientCbs, false);
    pClient->setConnectionParams(12, 24, 0, 60);
    pClient->setConnectTimeout(4);

    if (!pClient->connect(targetDevice)) {
      NimBLEDevice::deleteClient(pClient);
      pClient = nullptr;
      return false;
    }

    if (!pClient->secureConnection()) {
      pClient->disconnect();
      NimBLEDevice::deleteClient(pClient);
      pClient = nullptr;
      return false;
    }

    NimBLERemoteService* pHidSvc = pClient->getService(SERVICE_HID_UUID);
    if (!pHidSvc) {
      pClient->disconnect();
      NimBLEDevice::deleteClient(pClient);
      pClient = nullptr;
      return false;
    }

    bool subscribed = false;
    pRumbleChar = nullptr;
    NimBLERemoteCharacteristic* fallbackRumbleChar = nullptr;
    const std::vector<NimBLERemoteCharacteristic*>* pChars = pHidSvc->getCharacteristics(true);
    if (pChars) {
      for (auto* pChar : *pChars) {
        if (!pChar->getUUID().equals(CHAR_REPORT_UUID)) continue;
        if (pChar->canNotify()) {
          if (pChar->subscribe(true, notifyCallback, true)) {
            subscribed = true;
          }
        }
        if (pChar->canWrite() || pChar->canWriteNoResponse()) {
          // Prefer the exact HID Output Report ID 0x03 (Report Reference 0x2908 == {0x03, 0x02})
          NimBLERemoteDescriptor* pRef = pChar->getDescriptor(DESC_REPORT_REF_UUID);
          if (pRef) {
            auto val = pRef->readValue();
            if (val.size() >= 2 && (uint8_t)val[0] == 0x03 && (uint8_t)val[1] == 0x02) {
              pRumbleChar = pChar;
            }
          }
          if (!fallbackRumbleChar) fallbackRumbleChar = pChar;
        }
      }
    }
    if (!pRumbleChar) pRumbleChar = fallbackRumbleChar;

    if (!subscribed) {
      pRumbleChar = nullptr;
      pClient->disconnect();
      NimBLEDevice::deleteClient(pClient);
      pClient = nullptr;
      return false;
    }

    NimBLERemoteService* pBatSvc = pClient->getService(SERVICE_BATTERY_UUID);
    if (pBatSvc) {
      NimBLERemoteCharacteristic* pBatChar = pBatSvc->getCharacteristic(CHAR_BATTERY_UUID);
      if (pBatChar && pBatChar->canRead()) {
        batteryLevel = pBatChar->readValue<uint8_t>();
      }
    }

    connected = true;
    connectedMac = targetDevice->getAddress().toString().c_str();
    connectedName = targetDevice->getName().length() ? targetDevice->getName().c_str() : "Xbox Controller";
    if (!targetMac.equalsIgnoreCase(connectedMac)) {
      targetMac = connectedMac;
      configNeedsWrite = true;
    }
    queueRumble(35, 60, 10, 0, 0, 6, 1, 2); // Tactile welcome double-pulse on connect!
    return true;
  }

  void processSnakeInput(const XboxBleReport& rep, uint8_t pressedLo, uint8_t pressedHi) {
    if (pressedLo & 0x01) {
      if (snakeGameOver) resetSnakeGame();
      else snakePaused = !snakePaused;
    }
    if (pressedLo & 0x02) {
      activeMode = MODE_WLED;
      strip.trigger();
      return;
    }
    if (pressedLo & 0x08) snakeWallWrap = !snakeWallWrap;
    if (pressedLo & 0x10) resetSnakeGame();
    if (pressedLo & 0x40) { // LB: Previous Snake color palette
      snakePalette = (snakePalette + SNAKE_PAL_COUNT - 1) % SNAKE_PAL_COUNT;
      configNeedsWrite = true;
    }
    if (pressedLo & 0x80) { // RB: Next Snake color palette
      snakePalette = (snakePalette + 1) % SNAKE_PAL_COUNT;
      configNeedsWrite = true;
    }
    if (pressedHi & 0x08) snakePaused = !snakePaused;

    switch (rep.dpad) {
      case 1: queueSnakeDirection(DIR_UP);    break;
      case 3: queueSnakeDirection(DIR_RIGHT); break;
      case 5: queueSnakeDirection(DIR_DOWN);  break;
      case 7: queueSnakeDirection(DIR_LEFT);  break;
    }

    int32_t dx = (int32_t)rep.lx - 32768;
    int32_t dy = (int32_t)rep.ly - 32768;
    if (abs(dx) > deadzone || abs(dy) > deadzone) {
      if (abs(dx) > abs(dy)) {
        queueSnakeDirection(dx > 0 ? DIR_RIGHT : DIR_LEFT);
      } else {
        queueSnakeDirection(dy > 0 ? DIR_DOWN : DIR_UP);
      }
    }

    uint16_t scoreSpeedup = min((uint16_t)70, (uint16_t)(snakeScore * 3));
    uint16_t normalTick = max((uint16_t)55, (uint16_t)(baseSnakeIntervalMs - scoreSpeedup));
    if (rep.rt > 40) {
      currentSnakeIntervalMs = map(rep.rt, 40, 1023, normalTick, 35);
    } else {
      currentSnakeIntervalMs = normalTick;
    }
  }

  void processTetrisInput(const XboxBleReport& rep, uint8_t pressedLo, uint8_t pressedHi) {
    if (pressedHi & 0x08) {
      if (tetrisGameOver) resetTetrisGame();
      else tetrisPaused = !tetrisPaused;
    }
    if (pressedLo & 0x10) {
      resetTetrisGame();
      return;
    }
    if (pressedLo & 0x40) tetrisVerticalHold = !tetrisVerticalHold;
    if (pressedLo & 0x80) {
      activeMode = MODE_WLED;
      strip.trigger();
      return;
    }

    if (tetrisGameOver) {
      if (pressedLo & 0x01) resetTetrisGame();
      return;
    }
    if (tetrisPaused) return;

    if (pressedLo & 0x01) rotateTetrisPiece(1);
    if (pressedLo & 0x02) rotateTetrisPiece(-1);
    if (pressedLo & 0x08) {
      while (!tetrisCheckCollision(curPieceX, curPieceY + 1, curRotation)) {
        curPieceY++;
      }
      lockTetrisPieceAndClearLines();
      lastTetrisFallMs = millis();
      return;
    }

    int8_t moveCol = 0;
    bool softDrop = false;
    bool dpadNew = (rep.dpad != prevReport.dpad && rep.dpad != 0);
    uint32_t now = millis();
    bool stickReady = (now - lastTetrisMoveMs >= 115);

    int32_t dx = (int32_t)rep.lx - 32768;
    int32_t dy = (int32_t)rep.ly - 32768;

    if (!tetrisVerticalHold) {
      if (dpadNew) {
        if (rep.dpad == 1) moveCol = -1;
        if (rep.dpad == 5) moveCol = +1;
      } else if (stickReady && abs(dy) > deadzone) {
        moveCol = (dy > 0) ? +1 : -1;
        lastTetrisMoveMs = now;
      }
      if (rep.dpad == 3 || dx > (int32_t)deadzone || rep.rt > 80) softDrop = true;
    } else {
      if (dpadNew) {
        if (rep.dpad == 7) moveCol = -1;
        if (rep.dpad == 3) moveCol = +1;
      } else if (stickReady && abs(dx) > deadzone) {
        moveCol = (dx > 0) ? +1 : -1;
        lastTetrisMoveMs = now;
      }
      if (rep.dpad == 5 || dy > (int32_t)deadzone || rep.rt > 80) softDrop = true;
    }

    if (moveCol != 0 && !tetrisCheckCollision(curPieceX + moveCol, curPieceY, curRotation)) {
      curPieceX += moveCol;
    }

    if (softDrop && (now - lastTetrisFallMs >= 55)) {
      lastTetrisFallMs = now;
      stepTetrisGame();
    }
  }

  void processPongInput(const XboxBleReport& rep, uint8_t pressedLo, uint8_t pressedHi) {
    if (pressedLo & 0x01 || pressedHi & 0x08) {
      if (pongGameOver) resetPongGame();
      else pongPaused = !pongPaused;
    }
    if (pressedLo & 0x02) {
      activeMode = MODE_WLED;
      strip.trigger();
      return;
    }
    // X Button: Toggle 1-Player vs AI or 2-Player (Left Stick vs Right Stick)
    if (pressedLo & 0x08) {
      pongTwoPlayer = !pongTwoPlayer;
    }
    if (pressedLo & 0x10) {
      resetPongGame();
      return;
    }

    uint32_t now = millis();
    if (now - lastPongPaddleMs >= 55) {
      lastPongPaddleMs = now;
      int32_t ldy = (int32_t)rep.ly - 32768;
      if (rep.dpad == 1 || ldy < -(int32_t)deadzone) {
        if (pongLeftY > 0) pongLeftY--;
      } else if (rep.dpad == 5 || ldy > (int32_t)deadzone) {
        if (pongLeftY < (MATRIX_H - PONG_PADDLE_H)) pongLeftY++;
      }

      if (pongTwoPlayer) {
        int32_t rdy = (int32_t)rep.ry - 32768;
        if (rdy < -(int32_t)deadzone && pongRightY > 0) pongRightY--;
        else if (rdy > (int32_t)deadzone && pongRightY < (MATRIX_H - PONG_PADDLE_H)) pongRightY++;
      }
    }
  }

  void processBreakoutInput(const XboxBleReport& rep, uint8_t pressedLo, uint8_t pressedHi) {
    if (pressedLo & 0x01 || pressedHi & 0x08) {
      if (breakoutGameOver) resetBreakoutGame();
      else breakoutPaused = !breakoutPaused;
    }
    if (pressedLo & 0x02) {
      activeMode = MODE_WLED;
      strip.trigger();
      return;
    }
    if (pressedLo & 0x10) {
      resetBreakoutGame();
      return;
    }

    uint32_t now = millis();
    if (now - lastBreakoutPaddleMs >= 50) {
      lastBreakoutPaddleMs = now;
      int32_t ldy = (int32_t)rep.ly - 32768;
      if (rep.dpad == 1 || rep.dpad == 7 || ldy < -(int32_t)deadzone) {
        if (breakoutPaddleY > 0) breakoutPaddleY--;
      } else if (rep.dpad == 5 || rep.dpad == 3 || ldy > (int32_t)deadzone) {
        if (breakoutPaddleY < (MATRIX_H - BREAKOUT_PADDLE_H)) breakoutPaddleY++;
      }
    }
  }

  void processFroggerInput(const XboxBleReport& rep, uint8_t pressedLo, uint8_t pressedHi) {
    if (pressedLo & 0x01 || pressedHi & 0x08) {
      if (froggerGameOver) resetFroggerGame();
      else froggerPaused = !froggerPaused;
    }
    if (pressedLo & 0x02) {
      activeMode = MODE_WLED;
      strip.trigger();
      return;
    }
    if (pressedLo & 0x10) {
      resetFroggerGame();
      return;
    }

    uint32_t now = millis();
    bool dpadFresh = (rep.dpad != prevReport.dpad && rep.dpad != 0);
    if (dpadFresh || (now - lastFroggerMoveMs >= 165)) {
      int8_t dx = 0, dy = 0;
      if (rep.dpad == 1) dy = -1;
      else if (rep.dpad == 5) dy = 1;
      else if (rep.dpad == 7) dx = -1;
      else if (rep.dpad == 3) dx = 1;
      else {
        int32_t ldx = (int32_t)rep.lx - 32768;
        int32_t ldy = (int32_t)rep.ly - 32768;
        if (abs(ldx) > deadzone || abs(ldy) > deadzone) {
          if (abs(ldx) > abs(ldy)) dx = (ldx > 0) ? 1 : -1;
          else dy = (ldy > 0) ? 1 : -1;
        }
      }
      if (dx != 0 || dy != 0) {
        lastFroggerMoveMs = now;
        moveFrog(dx, dy);
      }
    }
  }

  void processStarfighterInput(const XboxBleReport& rep, uint8_t pressedLo, uint8_t pressedHi) {
    if (pressedHi & 0x08) {
      if (sfGameOver) resetStarfighterGame();
      else sfPaused = !sfPaused;
    }
    if (sfGameOver && (pressedLo & 0x01)) {
      resetStarfighterGame();
      return;
    }
    if (pressedLo & 0x02) {
      activeMode = MODE_WLED;
      strip.trigger();
      return;
    }
    if (pressedLo & 0x10) {
      resetStarfighterGame();
      return;
    }
    if (pressedLo & 0x08) { // X Button: Overdrive EMP Bomb
      triggerStarfighterBomb();
    }

    // Fire plasma laser when holding A or RT trigger
    if ((rep.buttonsLo & 0x01) || rep.rt > 100) {
      fireStarfighterLaser();
    }

    // 8-way ship flight in left combat zone (x = 1..8, y = 0..7)
    uint32_t now = millis();
    if (now - lastSfMoveMs >= 65) {
      int8_t dx = 0, dy = 0;
      switch (rep.dpad) {
        case 1: dy = -1; break;
        case 2: dx = 1; dy = -1; break;
        case 3: dx = 1; break;
        case 4: dx = 1; dy = 1; break;
        case 5: dy = 1; break;
        case 6: dx = -1; dy = 1; break;
        case 7: dx = -1; break;
        case 8: dx = -1; dy = -1; break;
        default: break;
      }
      if (dx == 0 && dy == 0) {
        int32_t ldx = (int32_t)rep.lx - 32768;
        int32_t ldy = (int32_t)rep.ly - 32768;
        if (abs(ldx) > deadzone) dx = (ldx > 0) ? 1 : -1;
        if (abs(ldy) > deadzone) dy = (ldy > 0) ? 1 : -1;
      }
      if (dx != 0 || dy != 0) {
        lastSfMoveMs = now;
        sfShipX = constrain((int)(sfShipX + dx), 1, 8);
        sfShipY = constrain((int)(sfShipY + dy), 0, MATRIX_H - 1);
      }
    }
  }

  void processGeoDashInput(const XboxBleReport& rep, uint8_t pressedLo, uint8_t pressedHi) {
    if (pressedHi & 0x08) {
      if (dashGameOver) resetGeoDashGame();
      else dashPaused = !dashPaused;
    }
    if (dashGameOver && (pressedLo & 0x01)) {
      resetGeoDashGame();
      return;
    }
    if (pressedLo & 0x02) {
      activeMode = MODE_WLED;
      strip.trigger();
      return;
    }
    if (pressedLo & 0x10) {
      resetGeoDashGame();
      return;
    }

    int32_t ldy = (int32_t)rep.ly - 32768;
    bool jumpNow = ((rep.buttonsLo & 0x01) != 0) || (rep.rt > 120) || (rep.dpad == 1) || (ldy < -(int32_t)deadzone);
    bool jumpEdge = ((pressedLo & 0x01) != 0) || (rep.dpad == 1 && prevReport.dpad != 1);
    dashJumpHeld = jumpNow;
    if (jumpEdge) {
      triggerGeoDashJump();
    }
  }

  void processBrickRacerInput(const XboxBleReport& rep, uint8_t pressedLo, uint8_t pressedHi) {
    if (pressedHi & 0x08) {
      if (racerGameOver) resetBrickRacerGame();
      else racerPaused = !racerPaused;
    }
    if (racerGameOver && (pressedLo & 0x01)) {
      resetBrickRacerGame();
      return;
    }
    if (pressedLo & 0x02) {
      activeMode = MODE_WLED;
      strip.trigger();
      return;
    }
    if (pressedLo & 0x10) {
      resetBrickRacerGame();
      return;
    }

    racerTurbo = ((rep.buttonsLo & 0x01) != 0) || (rep.rt > 120);

    if (!racerPaused && !racerGameOver) {
      uint8_t prevLane = racerLane;
      int32_t ldx = (int32_t)rep.lx - 32768;
      int32_t ldy = (int32_t)rep.ly - 32768;
      if (rep.dpad == 1 || rep.dpad == 7 || ldy < -(int32_t)deadzone || ldx < -(int32_t)deadzone) {
        racerLane = 0;
      } else if (rep.dpad == 5 || rep.dpad == 3 || ldy > (int32_t)deadzone || ldx > (int32_t)deadzone) {
        racerLane = 1;
      }
      if (racerLane != prevLane && checkBrickRacerCollision()) {
        racerGameOver = true;
        gameOverAnimMs = millis();
        queueRumble(100, 70, 42, 50, 50, 0, 0, 3);
      }
    }
  }

  void processControllerReport() {
    XboxBleReport rep = latestReport;
    hasNewReport = false;
    bool stateChanged = false;

    uint8_t pressedLo = rep.buttonsLo & ~prevReport.buttonsLo;
    uint8_t pressedHi = rep.buttonsHi & ~prevReport.buttonsHi;

    // View / Back Button (Hi Bit 2): Cycle Modes -> WLED -> Snake -> Tetris -> Pong -> Breakout -> Frogger -> Starfighter -> GeoDash -> BrickRacer -> WLED
    if (pressedHi & 0x04) {
      if (activeMode == MODE_WLED) {
        activeMode = MODE_SNAKE;
        if (bri == 0) bri = 128;
        resetSnakeGame();
      } else if (activeMode == MODE_SNAKE) {
        activeMode = MODE_TETRIS;
        if (bri == 0) bri = 128;
        resetTetrisGame();
      } else if (activeMode == MODE_TETRIS) {
        activeMode = MODE_PONG;
        if (bri == 0) bri = 128;
        resetPongGame();
      } else if (activeMode == MODE_PONG) {
        activeMode = MODE_BREAKOUT;
        if (bri == 0) bri = 128;
        resetBreakoutGame();
      } else if (activeMode == MODE_BREAKOUT) {
        activeMode = MODE_FROGGER;
        if (bri == 0) bri = 128;
        resetFroggerGame();
      } else if (activeMode == MODE_FROGGER) {
        activeMode = MODE_STARFIGHTER;
        if (bri == 0) bri = 128;
        resetStarfighterGame();
      } else if (activeMode == MODE_STARFIGHTER) {
        activeMode = MODE_GEODASH;
        if (bri == 0) bri = 128;
        resetGeoDashGame();
      } else if (activeMode == MODE_GEODASH) {
        activeMode = MODE_RACER;
        if (bri == 0) bri = 128;
        resetBrickRacerGame();
      } else {
        activeMode = MODE_WLED;
      }
      prevReport = rep;
      queueRumble(20, 40, 6, 0, 0, 0, 0, 1); // Subtle mode-switch confirmation tap
      colorUpdated(CALL_MODE_DIRECT_CHANGE);
      return;
    }

    if (activeMode == MODE_SNAKE) {
      processSnakeInput(rep, pressedLo, pressedHi);
      prevReport = rep;
      return;
    }
    if (activeMode == MODE_TETRIS) {
      processTetrisInput(rep, pressedLo, pressedHi);
      prevReport = rep;
      return;
    }
    if (activeMode == MODE_PONG) {
      processPongInput(rep, pressedLo, pressedHi);
      prevReport = rep;
      return;
    }
    if (activeMode == MODE_BREAKOUT) {
      processBreakoutInput(rep, pressedLo, pressedHi);
      prevReport = rep;
      return;
    }
    if (activeMode == MODE_FROGGER) {
      processFroggerInput(rep, pressedLo, pressedHi);
      prevReport = rep;
      return;
    }
    if (activeMode == MODE_STARFIGHTER) {
      processStarfighterInput(rep, pressedLo, pressedHi);
      prevReport = rep;
      return;
    }
    if (activeMode == MODE_GEODASH) {
      processGeoDashInput(rep, pressedLo, pressedHi);
      prevReport = rep;
      return;
    }
    if (activeMode == MODE_RACER) {
      processBrickRacerInput(rep, pressedLo, pressedHi);
      prevReport = rep;
      return;
    }

    // --- Normal WLED Lighting Mode ---
    Segment& seg = strip.getMainSegment();
    if (pressedLo & 0x01) {
      toggleOnOff();
      stateChanged = true;
    }
    if (pressedLo & 0x02) {
      effectCurrent = FX_MODE_STATIC;
      seg.setMode(FX_MODE_STATIC);
      seg.setColor(0, RGBW32(255, 200, 160, 0));
      stateChanged = true;
    }
    if (pressedLo & 0x08) {
      effectPalette = random(1, getPaletteCount());
      seg.setPalette(effectPalette);
      stateChanged = true;
    }
    if (pressedLo & 0x10) {
      effectCurrent = random(0, strip.getModeCount());
      seg.setMode(effectCurrent);
      stateChanged = true;
    }
    if (pressedLo & 0x40) {
      applyPreset(currentPreset > 1 ? currentPreset - 1 : 1);
    }
    if (pressedLo & 0x80) {
      applyPreset(currentPreset + 1);
    }

    if (pressedHi & 0x08) {
      nightlightActive = !nightlightActive;
      stateChanged = true;
    }

    if (rep.dpad != prevReport.dpad && rep.dpad != 0) {
      switch (rep.dpad) {
        case 1:
          effectCurrent = (effectCurrent + 1) % strip.getModeCount();
          seg.setMode(effectCurrent);
          stateChanged = true;
          break;
        case 5:
          effectCurrent = (effectCurrent == 0) ? (strip.getModeCount() - 1) : (effectCurrent - 1);
          seg.setMode(effectCurrent);
          stateChanged = true;
          break;
        case 3:
          effectPalette = (effectPalette + 1) % getPaletteCount();
          seg.setPalette(effectPalette);
          stateChanged = true;
          break;
        case 7:
          effectPalette = (effectPalette == 0) ? (getPaletteCount() - 1) : (effectPalette - 1);
          seg.setPalette(effectPalette);
          stateChanged = true;
          break;
      }
    }

    uint32_t now = millis();
    if (now - lastInputApplyMs >= 40) {
      lastInputApplyMs = now;

      int32_t dx = (int32_t)rep.lx - 32768;
      int32_t dy = (int32_t)rep.ly - 32768;
      uint32_t mag = sqrt(dx * dx + dy * dy);
      if (mag > deadzone) {
        float angle = atan2((float)dy, (float)dx);
        if (angle < 0) angle += 2.0f * PI;
        uint8_t hue = (uint8_t)((angle / (2.0f * PI)) * 255.0f);
        uint8_t sat = (uint8_t)constrain((mag * 255) / 32767, 0, 255);
        CRGB rgb = CHSV(hue, sat, 255);
        seg.setColor(0, RGBW32(rgb.r, rgb.g, rgb.b, 0));
        stateChanged = true;
      }

      int32_t rdy = 32768 - (int32_t)rep.ry;
      if (abs(rdy) > deadzone) {
        int16_t delta = (rdy > 0) ? map(rdy, deadzone, 32768, 1, 10)
                                  : -map(-rdy, deadzone, 32768, 1, 10);
        bri = constrain((int16_t)bri + delta, 1, 255);
        stateChanged = true;
      }

      if (rep.lt > 30) {
        effectSpeed = map(rep.lt, 30, 1023, 0, 255);
        seg.speed = effectSpeed;
        stateChanged = true;
      }

      if (rep.rt > 30) {
        effectIntensity = map(rep.rt, 30, 1023, 0, 255);
        seg.intensity = effectIntensity;
        stateChanged = true;
      }
    }

    prevReport = rep;
    if (stateChanged) {
      colorUpdated(CALL_MODE_DIRECT_CHANGE);
    }
  }

public:
  void setup() override {
    g_xboxUsermod = this;
    if (!enabled) return;

    resetSnakeGame();
    resetTetrisGame();
    resetPongGame();
    resetBreakoutGame();
    resetFroggerGame();
    resetStarfighterGame();
    resetGeoDashGame();
    resetBrickRacerGame();
  }

  void loop() override {
    if (!enabled || strip.isUpdating()) return;

    // Keep WiFi modem sleep enabled whenever BLE is active so WLED's handleConnection() doesn't call WiFi.setSleep(false)
    if (bleInitialized && noWifiSleep) {
      noWifiSleep = false;
      WiFi.setSleep(true);
    }

    // Defer NimBLE stack init and BLE operations to the main loop (never inside AsyncTCP HTTP callback!)
    if (!bleInitialized && millis() > 3000) {
      if (pendingScanRequest || (autoConnectSaved && targetMac.length() > 0) || autoConnectAny) {
        ensureBleInitialized();
      }
    }

    if (pendingDisconnect && !isConnecting) {
      pendingDisconnect = false;
      pRumbleChar = nullptr;
      hasPendingRumble = false;
      if (pClient) {
        if (pClient->isConnected()) pClient->disconnect();
        NimBLEDevice::deleteClient(pClient);
        pClient = nullptr;
      }
      connected = false;
      connectedName = "";
      connectedMac = "";
    }

    if (pendingClearBonds && !isConnecting) {
      pendingClearBonds = false;
      ensureBleInitialized();
      pRumbleChar = nullptr;
      hasPendingRumble = false;
      if (pClient) {
        if (pClient->isConnected()) pClient->disconnect();
        NimBLEDevice::deleteClient(pClient);
        pClient = nullptr;
      }
      connected = false;
      connectedName = "";
      connectedMac = "";
      targetMac = "";
      NimBLEDevice::deleteAllBonds();
      configNeedsWrite = true;
    }

    if (pendingConnectByMac && !isConnecting) {
      pendingConnectByMac = false;
      targetMac = pendingConnectMac;
      pRumbleChar = nullptr;
      hasPendingRumble = false;
      if (pClient) {
        if (pClient->isConnected()) pClient->disconnect();
        NimBLEDevice::deleteClient(pClient);
        pClient = nullptr;
      }
      connected = false;
      bool foundCached = false;
      for (auto& p : discoveredPads) {
        if (p.address.equalsIgnoreCase(targetMac) && p.hasAdv) {
          if (isScanning && bleInitialized) {
            NimBLEDevice::getScan()->stop();
            isScanning = false;
          }
          if (targetDevice) delete targetDevice;
          targetDevice = new NimBLEAdvertisedDevice(p.advCopy);
          shouldConnect = true;
          foundCached = true;
          break;
        }
      }
      if (!foundCached) {
        pendingClearList = false;
        pendingScanRequest = true;
      }
    }

    if (pendingScanRequest && !isConnecting) {
      pendingScanRequest = false;
      startScan(pendingClearList);
      pendingClearList = false;
    }

    if (shouldConnect && !isConnecting) {
      shouldConnect = false;
      launchConnectAsync();
    }

    if (connected && hasNewReport) {
      processControllerReport();
    }

    uint32_t now = millis();
    if (activeMode == MODE_SNAKE) {
      if (!snakePaused && !snakeGameOver && (now - lastSnakeStepMs >= currentSnakeIntervalMs)) {
        lastSnakeStepMs = now;
        stepSnakeGame();
      }
      strip.trigger();
    } else if (activeMode == MODE_TETRIS) {
      uint16_t levelSpeedup = min((uint16_t)300, (uint16_t)(tetrisLines * 12));
      uint16_t fallInterval = max((uint16_t)110, (uint16_t)(baseTetrisFallMs - levelSpeedup));
      if (!tetrisPaused && !tetrisGameOver && (now - lastTetrisFallMs >= fallInterval)) {
        lastTetrisFallMs = now;
        stepTetrisGame();
      }
      strip.trigger();
    } else if (activeMode == MODE_PONG) {
      if (!pongPaused && !pongGameOver && (now - lastPongStepMs >= 50)) {
        lastPongStepMs = now;
        stepPongGame();
      }
      strip.trigger();
    } else if (activeMode == MODE_BREAKOUT) {
      if (!breakoutPaused && !breakoutGameOver && (now - lastBreakoutStepMs >= 50)) {
        lastBreakoutStepMs = now;
        stepBreakoutGame();
      }
      strip.trigger();
    } else if (activeMode == MODE_FROGGER) {
      stepFroggerGame();
      strip.trigger();
    } else if (activeMode == MODE_STARFIGHTER) {
      if (!sfPaused && !sfGameOver && (now - lastSfStepMs >= 50)) {
        lastSfStepMs = now;
        stepStarfighterGame();
      }
      strip.trigger();
    } else if (activeMode == MODE_GEODASH) {
      if (!dashPaused && !dashGameOver && (now - lastDashStepMs >= 50)) {
        lastDashStepMs = now;
        stepGeoDashGame();
      }
      strip.trigger();
    } else if (activeMode == MODE_RACER) {
      if (!racerPaused && !racerGameOver && (now - lastRacerStepMs >= racerStepIntervalMs())) {
        lastRacerStepMs = now;
        stepBrickRacerGame();
      }
      strip.trigger();
    }

    // Persist any newly achieved high score cleanly once a game finishes or returns to WLED
    if (highScoreDirty) {
      bool shouldFlush = (activeMode == MODE_WLED) ||
        (activeMode == MODE_SNAKE && snakeGameOver) ||
        (activeMode == MODE_TETRIS && tetrisGameOver) ||
        (activeMode == MODE_PONG && pongGameOver) ||
        (activeMode == MODE_BREAKOUT && breakoutGameOver) ||
        (activeMode == MODE_FROGGER && froggerGameOver) ||
        (activeMode == MODE_STARFIGHTER && sfGameOver) ||
        (activeMode == MODE_GEODASH && dashGameOver) ||
        (activeMode == MODE_RACER && racerGameOver);
      if (shouldFlush) flushHighScoresIfDirty();
    }

    // Transmit any queued Xbox controller haptic rumble outside callbacks/HTTP handlers
    flushPendingRumble();

    if (!connected && !isScanning && !isConnecting && ((autoConnectSaved && targetMac.length() > 0) || autoConnectAny)) {
      if (now - lastScanAttemptMs > scanIntervalMs) {
        startScan(false);
      }
    }
  }

  void handleOverlayDraw() override {
    if (!enabled) return;
    switch (activeMode) {
      case MODE_SNAKE:       renderSnakeOverlay();       break;
      case MODE_TETRIS:      renderTetrisOverlay();      break;
      case MODE_PONG:        renderPongOverlay();        break;
      case MODE_BREAKOUT:    renderBreakoutOverlay();    break;
      case MODE_FROGGER:     renderFroggerOverlay();     break;
      case MODE_STARFIGHTER: renderStarfighterOverlay(); break;
      case MODE_GEODASH:     renderGeoDashOverlay();     break;
      case MODE_RACER:       renderBrickRacerOverlay();  break;
      default: break;
    }
  }

  void addToJsonInfo(JsonObject& root) override {
    JsonObject user = root["u"];
    if (user.isNull()) user = root.createNestedObject("u");

    // Keep Info modal ultra-light; full Xbox & Arcade UI lives in the dedicated Arcade main menu
    JsonArray statusArr = user.createNestedArray("Xbox Controller");
    if (!enabled) {
      statusArr.add("Disabled");
    } else if (connected) {
      String msg = connectedName;
      if (batteryLevel > 0) msg += " (" + String(batteryLevel) + "%)";
      statusArr.add(msg);
    } else if (isConnecting) {
      statusArr.add("Connecting...");
    } else if (isScanning) {
      statusArr.add("Scanning BLE...");
    } else if (targetMac.length() > 0) {
      statusArr.add("Disconnected");
    } else {
      statusArr.add("Not Paired");
    }
  }

  void addToJsonState(JsonObject& root) override {
    JsonObject xbox = root.createNestedObject("xbox");
    xbox["connected"] = (bool)connected;
    xbox["scanning"] = (bool)isScanning;
    xbox["connecting"] = (bool)isConnecting;
    xbox["name"] = connectedName;
    xbox["mac"] = connectedMac;
    xbox["targetMac"] = targetMac;
    xbox["battery"] = batteryLevel;
    const char* modeNames[9] = {"wled", "snake", "tetris", "pong", "breakout", "frogger", "starfighter", "geodash", "racer"};
    xbox["mode"] = (activeMode < 9) ? modeNames[activeMode] : "wled";
    xbox["snakeScore"] = snakeScore;
    xbox["snakeHigh"] = snakeHighScore;
    xbox["tetrisScore"] = tetrisScore;
    xbox["tetrisLines"] = tetrisLines;
    xbox["tetrisHigh"] = tetrisHighScore;
    xbox["pongLeft"] = pongScoreLeft;
    xbox["pongRight"] = pongScoreRight;
    xbox["pongStreak"] = pongWinStreak;
    xbox["pongHigh"] = pongHighScore;
    xbox["breakoutScore"] = breakoutScore;
    xbox["breakoutLives"] = breakoutLives;
    xbox["breakoutHigh"] = breakoutHighScore;
    xbox["froggerScore"] = froggerScore;
    xbox["froggerLives"] = froggerLives;
    xbox["froggerLevel"] = froggerLevel;
    xbox["froggerHigh"] = froggerHighScore;
    xbox["sfScore"] = sfScore;
    xbox["sfLives"] = sfLives;
    xbox["sfWave"] = sfWave;
    xbox["sfBombs"] = sfBombs;
    xbox["sfHigh"] = sfHighScore;
    xbox["dashScore"] = dashScore;
    xbox["dashLevel"] = dashLevel;
    xbox["dashHigh"] = dashHighScore;
    xbox["racerScore"] = racerScore;
    xbox["racerSpeed"] = racerSpeedLevel;
    xbox["racerHigh"] = racerHighScore;
    xbox["newBest"] = newRecordThisRun;
    xbox["wallWrap"] = snakeWallWrap;
    xbox["snakePal"] = snakePalette;
    xbox["tetrisVert"] = tetrisVerticalHold;
    xbox["pong2p"] = pongTwoPlayer;
    xbox["rumble"] = rumbleEnabled;

    JsonArray pads = xbox.createNestedArray("pads");
    for (size_t i = 0; i < discoveredPads.size(); i++) {
      JsonObject po = pads.createNestedObject();
      po["n"] = discoveredPads[i].name;
      po["m"] = discoveredPads[i].address;
      po["r"] = discoveredPads[i].rssi;
    }
  }

  void readFromJsonState(JsonObject& root) override {
    JsonObject xbox = root["xbox"];
    if (xbox.isNull()) return;

    if (xbox["scan"] | false) {
      pendingClearList = true;
      pendingScanRequest = true;
    }

    if (xbox["disconnect"] | false) {
      pendingDisconnect = true;
    }

    if (xbox.containsKey("connect")) {
      pendingConnectMac = xbox["connect"].as<String>();
      pendingConnectByMac = true;
    }

    if (xbox["clear_bonds"] | false) {
      pendingClearBonds = true;
    }

    if (xbox["resetHighs"] | false) {
      resetAllHighScores();
    }

    if (xbox.containsKey("wallWrap")) {
      snakeWallWrap = xbox["wallWrap"].as<bool>();
      configNeedsWrite = true;
    }
    if (xbox.containsKey("snakePal")) {
      int palVal = xbox["snakePal"].as<int>();
      if (palVal >= 0 && palVal < SNAKE_PAL_COUNT) {
        snakePalette = (uint8_t)palVal;
        configNeedsWrite = true;
      }
    }
    if (xbox.containsKey("tetrisVert")) {
      tetrisVerticalHold = xbox["tetrisVert"].as<bool>();
      configNeedsWrite = true;
    }
    if (xbox.containsKey("pong2p")) {
      pongTwoPlayer = xbox["pong2p"].as<bool>();
      configNeedsWrite = true;
    }
    if (xbox.containsKey("rumble")) {
      rumbleEnabled = xbox["rumble"].as<bool>();
      if (!rumbleEnabled) hasPendingRumble = false;
      configNeedsWrite = true;
    }
    if (xbox["testRumble"] | false) {
      queueRumble(65, 85, 14, 40, 40, 8, 1, 3);
    }

    if (xbox.containsKey("game")) {
      String g = xbox["game"].as<String>();
      if (g.equalsIgnoreCase("snake")) {
        activeMode = MODE_SNAKE;
        if (bri == 0) bri = 128;
        resetSnakeGame();
      } else if (g.equalsIgnoreCase("tetris")) {
        activeMode = MODE_TETRIS;
        if (bri == 0) bri = 128;
        resetTetrisGame();
      } else if (g.equalsIgnoreCase("pong")) {
        activeMode = MODE_PONG;
        if (bri == 0) bri = 128;
        resetPongGame();
      } else if (g.equalsIgnoreCase("breakout")) {
        activeMode = MODE_BREAKOUT;
        if (bri == 0) bri = 128;
        resetBreakoutGame();
      } else if (g.equalsIgnoreCase("frogger")) {
        activeMode = MODE_FROGGER;
        if (bri == 0) bri = 128;
        resetFroggerGame();
      } else if (g.equalsIgnoreCase("starfighter")) {
        activeMode = MODE_STARFIGHTER;
        if (bri == 0) bri = 128;
        resetStarfighterGame();
      } else if (g.equalsIgnoreCase("geodash")) {
        activeMode = MODE_GEODASH;
        if (bri == 0) bri = 128;
        resetGeoDashGame();
      } else if (g.equalsIgnoreCase("racer")) {
        activeMode = MODE_RACER;
        if (bri == 0) bri = 128;
        resetBrickRacerGame();
      } else {
        activeMode = MODE_WLED;
      }
    }
  }

  void addToConfig(JsonObject& root) override {
    JsonObject top = root.createNestedObject("XboxBLE");
    top["enabled"] = enabled;
    top["autoConnectSaved"] = autoConnectSaved;
    top["autoConnectAny"] = autoConnectAny;
    top["targetMac"] = targetMac;
    top["scanDurationSec"] = scanDurationSec;
    top["deadzone"] = deadzone;
    top["snakeSpeedMs"] = baseSnakeIntervalMs;
    top["snakeWallWrap"] = snakeWallWrap;
    top["snakePalette"] = snakePalette;
    top["tetrisVerticalHold"] = tetrisVerticalHold;
    top["pongTwoPlayer"] = pongTwoPlayer;
    top["rumbleEnabled"] = rumbleEnabled;
    top["serpentine8x32"] = customSerpentine;
    top["columnMajor8x32"] = customColumnMajor;
    top["hsSnake"] = snakeHighScore;
    top["hsTetris"] = tetrisHighScore;
    top["hsPong"] = pongHighScore;
    top["hsBreakout"] = breakoutHighScore;
    top["hsFrogger"] = froggerHighScore;
    top["hsStarfighter"] = sfHighScore;
    top["hsGeoDash"] = dashHighScore;
    top["hsRacer"] = racerHighScore;
  }

  bool readFromConfig(JsonObject& root) override {
    JsonObject top = root["XboxBLE"];
    if (top.isNull()) return false;

    getJsonValue(top["enabled"], enabled);
    getJsonValue(top["autoConnectSaved"], autoConnectSaved);
    getJsonValue(top["autoConnectAny"], autoConnectAny);
    getJsonValue(top["targetMac"], targetMac);
    getJsonValue(top["scanDurationSec"], scanDurationSec);
    getJsonValue(top["deadzone"], deadzone);
    getJsonValue(top["snakeSpeedMs"], baseSnakeIntervalMs);
    getJsonValue(top["snakeWallWrap"], snakeWallWrap);
    getJsonValue(top["snakePalette"], snakePalette);
    if (snakePalette >= SNAKE_PAL_COUNT) snakePalette = SNAKE_PAL_RAINBOW;
    getJsonValue(top["tetrisVerticalHold"], tetrisVerticalHold);
    getJsonValue(top["pongTwoPlayer"], pongTwoPlayer);
    getJsonValue(top["rumbleEnabled"], rumbleEnabled);
    getJsonValue(top["serpentine8x32"], customSerpentine);
    getJsonValue(top["columnMajor8x32"], customColumnMajor);
    getJsonValue(top["hsSnake"], snakeHighScore);
    getJsonValue(top["hsTetris"], tetrisHighScore);
    getJsonValue(top["hsPong"], pongHighScore);
    getJsonValue(top["hsBreakout"], breakoutHighScore);
    getJsonValue(top["hsFrogger"], froggerHighScore);
    getJsonValue(top["hsStarfighter"], sfHighScore);
    getJsonValue(top["hsGeoDash"], dashHighScore);
    getJsonValue(top["hsRacer"], racerHighScore);
    return true;
  }

  uint16_t getId() override {
    return 95;
  }
};

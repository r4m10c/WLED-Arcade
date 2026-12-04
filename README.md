<p align="center">
  <img src="assets/banner.png" alt="WLED-Arcade — Xbox BLE 8-in-1 Matrix Arcade" width="100%">
</p>

# WLED-Arcade

Direct **Xbox Wireless Controller (BLE HID)** + **8-in-1 8x32 Matrix Arcade** usermod running natively on **WLED v16** (ESP32 / ESP32-S3)—no PC, Raspberry Pi, or bridge script required.

## Highlights
* **Dedicated "Arcade" Main Menu in WLED:** Native gamepad button right in WLED's top bar for BLE scanning, pairing, game launching, persistent **All-8 High Scores Leaderboard**, and game settings toggles.
* **Native BLE Pairing & Haptic Rumble (`NimBLE-Arduino`):** Scan, bond, and save your Xbox controller MAC directly from the WLED UI, with non-blocking FreeRTOS connection, ESP32-S3 Wi-Fi/BLE coexistence (`WIFI_PS_MIN_MODEM`), and **context-aware BLE HID rumble + impulse trigger haptics** across all 8 games (toggleable in the Arcade menu).
* **Full WLED Lighting Control:** Left Stick (360° Hue/Saturation), Right Stick (Brightness), LT/RT Triggers (Effect Speed/Intensity), D-Pad & Bumpers (Effects, Palettes, Presets), A/B/X/Y (Power, Warm White, Random Palette/Effect).
* **8-in-1 8x32 Matrix Arcade (cycle anytime with View/Back button or Arcade UI):**
  * **Snake:** D-Pad/Left Stick steering, RT turbo boost, wall-wrap toggle (`X`), **6 selectable Snake Color Palettes** (`Rainbow`, `Neon Cyber`, `Inferno`, `Matrix Green`, `Ocean Ice`, or your **WLED Active Palette** via Arcade UI or `LB`/`RB`), timed **Golden Power-Ups** (random **+2 or +3** extra length & bonus points), and scrolling 5x7 `GAME OVER! SCORE:X` marquee.
  * **Tetris:** 8x32 well with ghost landing preview, wall kicks, hard drop (`X`), and horizontal/vertical flip (`LB`).
  * **Pong:** 1-Player vs. AI or **2-Player mode** (`X`) on one controller (Left Stick vs. Right Stick).
  * **Breakout:** 6 rainbow brick columns (48 bricks/wave), 3 lives, and progressive wave speeds.
  * **Frogger:** Classic 8-row horizontal crossing across 32 columns—dodge 2 highway lanes, ride 3 drifting river log currents, and claim all 4 goal lily pads to level up!
  * **Starfighter *(Original 8x32 Space Shooter)*:** Fly an 8-way neon starfighter through a parallax starfield, fire plasma lasers (`A`/`RT`) down the 32-pixel corridor against Scouts, diagonal Weavers, and 2-HP Armored Cruisers, and unleash Overdrive EMP Shockwave Bombs (`X`)!
  * **Geo Dash:** Procedurally generated neon runner with spikes, pits, and multi-tier elevated platforms—every landing propagates a vivid **neon ripple shockwave** outward along the landed platform!
  * **Brick Racer:** Classic handheld LCD Brick Racing game faithfully adapted to 32×8—exact 4×3 Brick Car silhouette, scrolling dashed road guardrails, 2-lane weaving across 10 speed levels, and Nitro Turbo boost (`A`/`RT`)!

## Supported Controllers
* Xbox Series X|S Wireless Controller (Model 1914)
* Xbox One Bluetooth Controller (Model 1708, updated to BLE firmware)
* Xbox Elite Series 2 & Xbox Adaptive Controller

---

## Installation

### Option 1: Flash Pre-Built Binary (Easiest — No Compiling)
1. Download the `.bin` matching your board from the **Releases** page (e.g., `WLED_16.0.1_ESP32-S3_16MB_opi_Arcade.bin`).
2. Open your WLED web UI → **Config → Security & Updates → Manual OTA Update** (or `http://<your-wled-ip>/update`).
3. Select the `.bin` file and click **Update**. Your Wi-Fi, presets, and 8x32 matrix settings are preserved.

### Option 2: Compile Yourself into WLED v16
```bash
git clone --depth 1 --branch v16.0.1 https://github.com/Aircoookie/WLED.git
git clone https://github.com/r4m10c/WLED-Arcade.git
cd WLED

# Optional (Recommended): Add the dedicated "Arcade" button & modal to WLED's top bar
git apply ../WLED-Arcade/ui_patch/arcade-main-menu.patch
npm ci && npm run build

# Copy example PlatformIO override (pointing to WLED-Arcade) and compile
cp ../WLED-Arcade/examples/platformio_override.ini ./platformio_override.ini
pio run -e esp32s3_16MB_opi_arcade
```
*(Or in any existing WLED v16 `platformio_override.ini`, simply add `https://github.com/r4m10c/WLED-Arcade.git` under `custom_usermods`!)*

---

## Xbox Controller Button Mapping

| Mode | Control | Action |
| :--- | :--- | :--- |
| **Global** | **View / Back** | Cycle `WLED → Snake → Tetris → Pong → Breakout → Frogger → Starfighter → Geo Dash → Brick Racer` |
| **WLED** | **Left Stick / Right Stick (Y)** | 360° Hue & Saturation / Brightness |
| **WLED** | **LT / RT Triggers** | Effect Speed / Effect Intensity |
| **WLED** | **D-Pad / LB & RB** | Cycle Effects & Palettes / Presets |
| **WLED** | **A / B / X / Y** | Power / Warm White / Random Palette / Random Effect |
| **Snake** | **D-Pad or Left Stick / RT** | Steer / Turbo Boost |
| **Snake** | **A / B / X / Y** | Pause or Retry / Exit / Toggle Wall Wrap / New Game |
| **Snake** | **LB / RB** | Cycle Snake Color Palette (Rainbow, Neon, Inferno, Matrix, Ocean, WLED Active) |
| **Tetris** | **A / B / X** | Rotate CW / Rotate CCW / Instant Hard Drop |
| **Tetris** | **LB / RB / Y** | Flip Horizontal↔Vertical / Exit / New Game |
| **Pong** | **Left Stick / Right Stick (2P)** | Left Paddle / Right Paddle (`X` toggles 1P vs AI / 2P) |
| **Breakout** | **D-Pad or Left Stick** | Move Paddle (`A` Pause/Retry, `B` Exit, `Y` New Game) |
| **Frogger** | **D-Pad or Left Stick** | Hop 1 Tile (`A` Pause/Retry, `B` Exit, `Y` New Game) |
| **Starfighter** | **Left Stick / D-Pad** | 8-Way Flight (`A`/`RT` Fire Laser, `X` EMP Bomb, `Menu` Pause, `B` Exit, `Y` New Game) |
| **Geo Dash** | **A / RT / Up** | Jump (hold to auto-hop, lands with platform ripple! `Menu` Pause, `B` Exit, `Y` New Game) |
| **Brick Racer** | **Up/Down or L-Stick** | Switch Lane (Hold `A`/`RT` Nitro Turbo, `Menu` Pause, `B` Exit, `Y` New Game) |

---

## Running Unit Tests Locally

```bash
g++ -std=c++14 -Wall -Wextra -DWLED_ARCADE_UNIT_TEST -Itest -Isrc test/test_wled_arcade.cpp -o test_wled_arcade
./test_wled_arcade
```

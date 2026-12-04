# 362project
Let's Go Golfing: a mini golf game for the ECE 362 Proton board (RP2350B).

| Objective | Peripheral | Code |
|---|---|---|
| Display course, ball, aim line, power meter, obstacles on the TFT LCD | SPI1 | `src/lcd.c` |
| Joystick sets where the ball goes and how hard | ADC | `src/joystick.c` |
| Sound effects on a speaker | PWM | `src/speaker.c` |
| Store game info (games played, best/last round, best per hole) on EEPROM | I2C0 | `src/eeprom.c` |

## Breadboard wiring (all pins are in `src/pins.h`)

| Part | Part pin | Proton GPIO |
|---|---|---|
| TFT LCD (ILI9341) | SCK | 10 |
| | SDI (MOSI) | 11 |
| | SDO (MISO) | 12 |
| | CS | 13 |
| | DC | 14 |
| | RESET | 15 |
| | VCC, LED | power (3.3 V) |
| Speaker | PWM -> 1k -> NPN base | 16 |
| Joystick (**3.3 V, not 5 V**) | SW | 38 |
| | VRx | 40 (ADC0) |
| | VRy | 41 (ADC1) |
| EEPROM 24xx32 | SDA (+ 2k-4.7k pull-up to 3.3 V) | 28 |
| | SCL (+ 2k-4.7k pull-up to 3.3 V) | 29 |
| | A0, A1, A2, WP | GND |

## Build / upload
Same as the labs: open this folder in VS Code with PlatformIO, then use the
PlatformIO **Build** and **Upload** buttons (uploads through the Proton's picoprobe).

## How to play
- Leave the joystick centered at power-up (it calibrates itself).
- Title screen shows the saved stats from the EEPROM. Press the button to play,
  hold it 3 s to reset the saved scores.
- Push the stick toward where you want the ball to go: the further you push,
  the longer the aim line and fuller the power meter.
- Press and hold the button to lock the shot (aim line turns orange), release to putt.
- Water = +1 stroke penalty and the ball goes back. Sand slows the ball down.
- If the aim is mirrored, set `FLIP_X` / `FLIP_Y` to 1 at the top of `src/game.c`.

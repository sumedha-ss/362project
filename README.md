
# Let's Go Golfing – ECE 362 Final Project

Let's Go Golfing is an embedded mini-golf game developed using the RP2350B microcontroller on the ECE 362 Proton board. The project utilizes four main hardware peripherals: SPI, ADC, PWM, and I2C.

## 1. SPI – TFT LCD Display

**Files:** `lcd.c`, `lcd.h`

SPI is used to communicate with the ILI9341 TFT LCD display. The display renders the golf course, ball, obstacles, aiming line, power meter, menus, and scores.

### Configuration

- SPI instance: SPI1
- Requested clock frequency: 24 MHz
- SPI mode: Mode 0 (CPOL = 0, CPHA = 0)
- Data transfer size: 8 bits
- Bit order: MSB first
- Display resolution: 320 × 240 pixels (landscape)
- Color format: RGB565 (16 bits per pixel)

### Pin Assignments

| Signal | GPIO |
|--------|------|
| SCK    | 10   |
| MOSI   | 11   |
| MISO   | 12   |
| CS     | 13   |
| DC     | 14   |
| RESET  | 15   |

### Implementation

The `lcd_init()` function initializes SPI, configures the GPIO pins, resets the display, and sends the commands necessary to configure the LCD.

The DC pin distinguishes between commands and data, while the CS pin selects the display during communication. Data is transmitted using `spi_write_blocking()`.

The display uses RGB565 color encoding, where each pixel consists of 5 red bits, 6 green bits, and 5 blue bits.

The SPI signals serve the following purposes:

- SCK: Provides the clock signal for data transmission.
- MOSI: Transmits commands and pixel data from the microcontroller to the LCD.
- MISO: Allows data to be returned from the LCD, although the current driver does not perform LCD reads.
- CS: Selects the LCD when pulled low.
- DC: Distinguishes between commands (low) and data (high).
- RESET: Resets the LCD controller.

### Key Functions

| Function | Purpose |
|----------|---------|
| `lcd_init()` | Initializes SPI and the LCD |
| `command()` | Sends commands and associated data to the LCD |
| `window()` | Sets the rectangular region of the display to update |
| `lcd_fill_rect()` | Fills a rectangular region with a specified color |
| `lcd_fill_circle()` | Draws filled circles for the golf ball and hole |
| `lcd_draw_line()` | Uses Bresenham's algorithm to draw lines |
| `lcd_draw_text()` | Displays text using a 5 × 7 pixel font |
| `lcd_draw_text_scaled()` | Displays text at different sizes |

### Hardware Functions Used

- `spi_init()`
- `spi_set_format()`
- `spi_write_blocking()`
- `gpio_set_function()`
- `gpio_put()`

---

## 2. ADC – Joystick Input

**Files:** `joystick.c`, `joystick.h`

The ADC is used to read the analog X and Y outputs of the joystick. These readings determine the direction and power of the golf shot.

### Configuration

- ADC resolution: 12 bits
- ADC output range: 0–4095
- Calibrated center value: 2048
- Reference voltage: nominally 3.3 V
- Samples averaged per reading: 8
- Samples per calibration: 64 averaged readings per axis
- Joystick dead zone: 300
- Button debounce interval: 20 ms

### Pin Assignments

| Signal | GPIO | ADC Channel |
|--------|------|-------------|
| Joystick X | 40 | ADC0 |
| Joystick Y | 41 | ADC1 |
| Joystick Button | 38 | N/A (GPIO) |

### Implementation

The `joystick_init()` function initializes the ADC and configures GPIO40 and GPIO41 as analog inputs.

The `raw()` function selects the appropriate ADC channel, discards the first conversion after channel selection, and averages eight subsequent conversions to reduce noise.

During startup, `joystick_calibrate()` measures the resting position of the joystick. The `normalize()` function maps the measured values to a range of 0–4095, with the resting position mapped to 2048.

In `game.c`, the `read_stick()` function subtracts the center value from both ADC readings and applies smoothing and a radial dead zone.

### Shot Direction and Power

The centered joystick coordinates are calculated as:

```
x = ADC_X - 2048
y = ADC_Y - 2048
```

The game also applies axis inversion and smoothing as configured.

The shot direction is calculated using:

```
angle = atan2(y, x)
```

The joystick displacement is calculated using:

```
magnitude = sqrt(x² + y²)
```

If the magnitude is within the dead zone, the joystick is treated as centered.

Otherwise, shot power is calculated using:

```
power = (magnitude - DEADZONE) / (FULL_DEFLECT - DEADZONE)
```

The power is capped at 1.0. Moving the joystick farther from its center increases the power of the shot.

### Joystick Button

The joystick button uses GPIO38 as an active-low digital input with an internal pull-up resistor.

- Released: Logic HIGH
- Pressed: Logic LOW

A 20 ms software debounce prevents unintended button presses caused by mechanical bouncing.

Pressing the button locks the shot direction and power, while releasing it launches the ball.

### Key Functions

| Function | Purpose |
|----------|---------|
| `joystick_init()` | Initializes the ADC and joystick button |
| `raw()` | Selects an ADC channel and averages readings |
| `joystick_calibrate()` | Determines the joystick's resting position |
| `normalize()` | Adjusts ADC readings around the calibrated center |
| `adc_read_x()` | Returns the normalized X-axis reading |
| `adc_read_y()` | Returns the normalized Y-axis reading |
| `button_down()` | Returns the debounced button state |
| `read_stick()` | Converts joystick readings into shot direction and power in `game.c` |

### Hardware Functions Used

- `adc_init()`
- `adc_gpio_init()`
- `adc_select_input()`
- `adc_read()`
- `gpio_init()`
- `gpio_set_dir()`
- `gpio_pull_up()`
- `gpio_get()`

---

## 3. PWM – Speaker and Sound Effects

**Files:** `speaker.c`, `speaker.h`

PWM is used to generate sound effects for different events throughout the golf game. Different frequencies and note durations produce distinct sound effects.

### Configuration

- Speaker GPIO: 16
- PWM slice: 0
- PWM channel: A
- Target PWM counter frequency: 1 MHz
- Duty cycle: approximately 50% during tones
- Sound sequencer interval: 5 ms

### Implementation

The `speaker_init()` function configures GPIO16 for PWM output and determines its corresponding PWM slice and channel.

The system clock is divided down to 1 MHz using the PWM clock divider.

```
Clock Divider = System Clock Frequency / 1,000,000
```

For a 150 MHz system clock:

```
Clock Divider = 150,000,000 / 1,000,000
              = 150
```

The PWM wrap value determines the frequency of the generated square wave.

```
Wrap = (1,000,000 / Desired Frequency) - 1
```

For example, to generate a 1000 Hz tone:

```
Wrap = (1,000,000 / 1000) - 1
     = 999
```

The channel level controls the duty cycle.

```
Channel Level = (Wrap + 1) × Duty Cycle
```

For a 50% duty cycle:

```
Channel Level = (999 + 1) × 0.5
              = 500
```

A 50% duty cycle produces a square wave, while a channel level of zero silences the speaker.

The PWM output is intended to drive an NPN transistor through a 1 kΩ resistor, allowing the transistor to switch current through the speaker.

### Sound Effects

| Sound | Game Event |
|-------|------------|
| `SND_PUTT` | Ball is launched |
| `SND_BOUNCE` | Ball collides with a wall above the sound threshold |
| `SND_WATER` | Ball enters a water hazard |
| `SND_HOLE` | Ball enters the hole |
| `SND_HOLE_IN_ONE` | Hole completed in one stroke |

Each sound effect consists of a sequence of notes, where each note has a frequency and duration.

### Timer and Interrupts

A repeating timer invokes `sequencer_cb()` every 5 ms.

The callback:

1. Decreases the remaining duration of the current note.
2. Checks whether the note has finished.
3. Advances to the next note if necessary.
4. Silences the speaker when the sequence is complete.

This design allows sound effects to play without blocking the game loop.

Interrupts are temporarily disabled when changing the active sound sequence to prevent conflicts between the game and timer callback.

### Key Functions

| Function | Purpose |
|----------|---------|
| `speaker_init()` | Initializes PWM and the repeating timer |
| `set_tone()` | Configures the PWM frequency and duty cycle |
| `start_note()` | Starts the current note in a sequence |
| `sequencer_cb()` | Advances through the sound sequence |
| `sound_play()` | Starts a selected sound effect |
| `speaker_stop()` | Stops sound playback |

### Hardware Functions Used

- `gpio_set_function()`
- `pwm_gpio_to_slice_num()`
- `pwm_gpio_to_channel()`
- `pwm_set_clkdiv()`
- `pwm_set_wrap()`
- `pwm_set_counter()`
- `pwm_set_chan_level()`
- `pwm_set_enabled()`
- `clock_get_hz()`
- `add_repeating_timer_ms()`
- `save_and_disable_interrupts()`
- `restore_interrupts()`

---

## 4. I2C – EEPROM Data Storage

**Files:** `eeprom.c`, `eeprom.h`

I2C is used to communicate with an external EEPROM that stores game statistics. EEPROM provides non-volatile storage, allowing scores and statistics to remain available after the microcontroller is powered off or reset.

### Configuration

- I2C instance: I2C0
- Requested clock frequency: 400 kHz (Fast Mode)
- EEPROM: 24AA32 / 24LC32
- EEPROM capacity: 32 Kbits (4 KB)
- EEPROM device address: `0x50`
- Memory address size: 16 bits
- Page size: 32 bytes
- Game save address: `0x0000`
- Communication timeout: 20 ms

### Pin Assignments

| Signal | GPIO |
|--------|------|
| SDA    | 28   |
| SCL    | 29   |

### Implementation

The `init_i2c()` function initializes I2C0 at 400 kHz and configures the SDA and SCL pins.

I2C uses two communication lines:

- SDA: Serial data line used to transmit and receive data.
- SCL: Serial clock line used to synchronize communication.

Both lines use open-drain signaling and require pull-up resistors to maintain a high logic level when the bus is idle. External pull-up resistors are recommended, and the internal pull-ups are also enabled.

### EEPROM Writing

The `eeprom_write()` function constructs a buffer containing:

1. High byte of the memory address.
2. Low byte of the memory address.
3. Data to be stored.

The write transaction follows this general structure:

```
START → Device Address + Write
      → Memory Address High Byte
      → Memory Address Low Byte
      → Data Bytes
      → STOP
```

The buffer is transmitted using `i2c_write_timeout_us()`.

Writes are restricted to a single EEPROM page to prevent data from wrapping around the page boundary.

After writing, `eeprom_wait_ready()` uses ACK polling to determine when the EEPROM has completed its internal write cycle.

### EEPROM Reading

The `eeprom_read()` function first transmits the 16-bit memory address to the EEPROM without generating a STOP condition.

A repeated START condition is then used to read the requested data through `i2c_read_timeout_us()`.

```
START → Device Address + Write
      → Memory Address High Byte
      → Memory Address Low Byte
      → REPEATED START
      → Device Address + Read
      → Data Bytes
      → STOP
```

Timeouts prevent the game from hanging indefinitely if the EEPROM is disconnected or communication fails.

### Stored Game Data

The `golf_save_t` structure contains the persistent game statistics.

| Field | Description |
|-------|-------------|
| `valid` | Two-character identifier (`GF`) indicating valid save data |
| `games_played` | Number of completed rounds |
| `best_stroke` | Best stroke count for each hole |
| `best_round` | Lowest total stroke count for a completed round |
| `last_round` | Total stroke count from the most recent round |

The entire save structure fits within one 32-byte EEPROM page.

When the game starts, the saved data is loaded and validated. If the identifier is invalid, the game initializes an empty save structure.

The game updates and stores statistics as holes and rounds are completed.

### Key Functions

| Function | Purpose |
|----------|---------|
| `init_i2c()` | Initializes I2C and its GPIO pins |
| `eeprom_write()` | Writes data to the EEPROM |
| `eeprom_read()` | Reads data from the EEPROM |
| `eeprom_wait_ready()` | Waits for the EEPROM write cycle to complete |
| `golf_load_save()` | Loads and validates saved game statistics |
| `golf_store_save()` | Stores the current game statistics |
| `golf_clear_save()` | Resets the saved statistics |
| `golf_record_hole_score()` | Provides a helper for updating stored hole scores |

### Hardware Functions Used

- `i2c_init()`
- `i2c_write_timeout_us()`
- `i2c_read_timeout_us()`
- `gpio_set_function()`
- `gpio_pull_up()`

---

## Peripheral Summary

| Peripheral | Component | Purpose | GPIO Pins | Source File |
|------------|-----------|---------|-----------|-------------|
| SPI1 | ILI9341 TFT LCD | Game graphics and interface | 10–15 | `lcd.c` |
| ADC | Analog joystick | Shot direction and power | 40, 41 | `joystick.c` |
| PWM | Speaker | Game sound effects | 16 | `speaker.c` |
| I2C0 | EEPROM | Persistent game statistics | 28, 29 | `eeprom.c` |

All peripheral pin assignments are defined in `pins.h`.

The peripherals are initialized in `main.c` before the game begins:

```c
lcd_init();        // SPI
joystick_init();   // ADC and GPIO
speaker_init();    // PWM
init_i2c();        // I2C

game_init();
```

The main game loop calls `game_tick()` with a target interval of 16 ms, corresponding to approximately 60 updates per second.

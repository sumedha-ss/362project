cmake_minimum_required



add_executable(golf_game
    main.c
    game.c
    speaker.c
    lcd.c
    joystick.c
    eeprom.c
)

target_link_libraries(golf_game
    pico_stdlib
    hardware_gpio
    hardware_pwm
    hardware_spi
    hardware_i2c
    hardware_adc
    hardware_clocks
    hardware_sync
)

pico_add_extra_outputs(golf_game)
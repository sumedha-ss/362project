add_executable(golf_game
    main.c
    game.c
    Speaker.c
    lcd.c
    joystick.c
    EEProm.c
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
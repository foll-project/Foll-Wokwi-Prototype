#include "wokwi-api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h> 

typedef struct {
  uart_dev_t uart;
} chip_state_t;

void chip_timer_callback(void *data) {
  chip_state_t *chip = (chip_state_t*)data;
  // Frase NMEA estándar de prueba (formato exacto DDMM.MMMM)
  const char *msg = "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A\r\n";
  uart_write(chip->uart, (uint8_t*)msg, strlen(msg));
}

void chip_init() {
  chip_state_t *chip = malloc(sizeof(chip_state_t));
  const uart_config_t uart_config = {
    .tx = pin_init("TX", OUTPUT),
    .rx = pin_init("RX", INPUT),
    .baud_rate = 9600,
  };
  chip->uart = uart_init(&uart_config);
  const timer_config_t timer_config = {
    .callback = chip_timer_callback,
    .user_data = chip,
  };
  timer_t timer = timer_init(&timer_config);
  timer_start(timer, 1000, true);
}
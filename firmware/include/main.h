#pragma once
#include <stdbool.h>
#include "stm32f4xx_hal.h"

#define BOARD_LED_R_GPIO_Port GPIOF
#define BOARD_LED_R_Pin       GPIO_PIN_12
#define BOARD_LED_B_GPIO_Port GPIOF
#define BOARD_LED_B_Pin       GPIO_PIN_11
#define LCD_RST_GPIO_Port     GPIOD
#define LCD_RST_Pin           GPIO_PIN_3
#define LCD_BL_GPIO_Port      GPIOF
#define LCD_BL_Pin            GPIO_PIN_9
#define KEY_ACK               GPIO_PIN_0  /* PC0, left */
#define KEY_TEST              GPIO_PIN_4  /* PC4, right */

extern UART_HandleTypeDef huart1;
extern I2C_HandleTypeDef hi2c2;
void SystemClock_Config(void);
void MX_GPIO_Init(void);
void MX_USART1_UART_Init(void);
void MX_FSMC_Init(void);
void MX_I2C2_Init(void);
void buzzer_init(void);
void buzzer_set(bool on);
void Error_Handler(void) __attribute__((noreturn));

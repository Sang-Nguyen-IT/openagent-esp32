#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

// OpenAgent Mini — dual-screen AI robot board.
// Pin contract: docs/robot/OPENAGENT_MINI_BOARD.md in the OpenAgent repo.
// Core pack only (lite): INMP441 mic + MAX98357A amp + one GC9A01 face
// display. The second (info) display and the motion pack land in later
// firmware phases; their pins are reserved in the spec, not defined here.

#include <driver/gpio.h>

#define AUDIO_INPUT_SAMPLE_RATE  16000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000

// Simplex I2S: separate mic and speaker peripherals (no codec chip).
#define AUDIO_I2S_METHOD_SIMPLEX

// INMP441 microphone — exact electron-bot mapping.
#define AUDIO_I2S_MIC_GPIO_WS   GPIO_NUM_42
#define AUDIO_I2S_MIC_GPIO_SCK  GPIO_NUM_40
#define AUDIO_I2S_MIC_GPIO_DIN  GPIO_NUM_41

// MAX98357A speaker amp — exact electron-bot mapping.
#define AUDIO_I2S_SPK_GPIO_DOUT GPIO_NUM_17
#define AUDIO_I2S_SPK_GPIO_BCLK GPIO_NUM_18
#define AUDIO_I2S_SPK_GPIO_LRCK GPIO_NUM_8

// Buttons
#define BOOT_BUTTON_GPIO        GPIO_NUM_0
#define VOLUME_UP_BUTTON_GPIO   GPIO_NUM_NC
#define VOLUME_DOWN_BUTTON_GPIO GPIO_NUM_NC
#define BUILTIN_LED_GPIO        GPIO_NUM_NC

// Face display: GC9A01 240x240 round over shared SPI2 bus.
// SCK/MOSI will be shared with the info display in the dual-display phase;
// this panel owns CS/DC/RST/BL of the face screen.
#define DISPLAY_SPI_SCK_PIN     GPIO_NUM_11
#define DISPLAY_SPI_MOSI_PIN    GPIO_NUM_10
#define DISPLAY_CS_PIN          GPIO_NUM_12
#define DISPLAY_DC_PIN          GPIO_NUM_13
#define DISPLAY_RST_PIN         GPIO_NUM_9
#define DISPLAY_BACKLIGHT_PIN   GPIO_NUM_38

#define DISPLAY_WIDTH   240
#define DISPLAY_HEIGHT  240
#define DISPLAY_MIRROR_X true
#define DISPLAY_MIRROR_Y false
#define DISPLAY_SWAP_XY false
#define DISPLAY_INVERT_COLOR    true
#define DISPLAY_RGB_ORDER  LCD_RGB_ELEMENT_ORDER_BGR
#define DISPLAY_OFFSET_X  0
#define DISPLAY_OFFSET_Y  0
#define DISPLAY_BACKLIGHT_OUTPUT_INVERT false
#define DISPLAY_SPI_MODE 0
#define LCD_TYPE_GC9A01_SERIAL

#endif // _BOARD_CONFIG_H_

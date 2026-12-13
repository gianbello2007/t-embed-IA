#pragma once

// TFT_eSPI setup for the ST7789 in the T-Embed CC1101 Plus.  The panel is
// physically 170x320; Display.cpp selects landscape rotation (320x170).
#define ST7789_DRIVER
// LilyGo's own setup for this board (Setup214_LilyGo_T_Embed_PN532.h) routes
// the panel through HSPI: with espressif32 6.x, TFT_eSPI's direct register
// writes on the default FSPI port leave the ST7789 blank on the ESP32-S3.
// The MicroSD shares this same SPIClass (Display::spi()), so both devices use
// one SPI host and the GPIO matrix routing never flips between hosts.
#define USE_HSPI_PORT
#define TFT_WIDTH 170
#define TFT_HEIGHT 320
#define TFT_MISO 10
#define TFT_MOSI 9
#define TFT_SCLK 11
#define TFT_CS 41
#define TFT_DC 16
#define TFT_RST -1
// TFT_eSPI drives the backlight high during init(); Display then applies the
// AW9364 brightness sequence.
#define TFT_BL 21

// No touch controller on this board: silence the TOUCH_CS reminder.
#define DISABLE_ALL_LIBRARY_WARNINGS
#define TFT_BACKLIGHT_ON HIGH
#define TFT_RGB_ORDER TFT_RGB
#define TFT_INVERSION_ON
#define SPI_FREQUENCY 40000000
#define SPI_READ_FREQUENCY 20000000
#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT4
#define LOAD_FONT6
#define LOAD_FONT7
#define LOAD_FONT8
#define SMOOTH_FONT

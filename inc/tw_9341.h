#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Landscape size. The panel itself is 240x320 (portrait), the MADCTL value
 * below swaps rows and columns to get this. */
#define SCREEN_SIZE_X 320u
#define SCREEN_SIZE_Y 240u

/* Value sent with the MADCTL (memory access control) command during init.
 * Some modules need a different one, bits are listed below. */
#ifndef MADCTL_ORIENT
#define MADCTL_ORIENT 0x28
#endif

/*
ok check it so basically 

->0x80 gives us a vertical flip
->0x40 horizontal mirror
->0x20 row/col swap
->0x08 red/blue swap

*/

typedef enum {
	ILI9341_COLOR_MODE_FULL = 0,
	ILI9341_COLOR_MODE_8COLOR = 1
} ili9341_color_mode_e;

/**
Pin toggles:
 \param state (bool): 0 for lo, 1 for hi
*/
/* These live in main.c. D/C is what the ILI9225 called RS. */
void mk_ili9341_set_rst(bool state);
void mk_ili9341_set_dc(bool state);
void mk_ili9341_set_cs(bool state);
void mk_ili9341_set_led(bool state);


//spi r/w
/* Also in main.c. write8 is for commands and parameters, write16 for RGB565
 * pixels. Neither may return before everything has been sent. */
void mk_ili9341_spi_write8(const uint8_t* b, size_t len);
void mk_ili9341_spi_write16(const uint16_t *halfwords, size_t len);
#if MK_ILI9341_READ_AVAILABLE
uint16_t mk_ili9341_spi_read16(void);
#endif


//delay util func
void mk_ili9341_delay_ms(unsigned ms);

/*    Driver-api     */
unsigned mk_ili9341_init(void);

#if MK_ILI9341_READ_AVAILABLE
/**
 * Read the current line being driven by the LCD. Can help with tearing
 * mitigation.
 * \return Line driven by LCD.
 */
unsigned mk_ili9341_read_driving_line(void);
#endif

/* Window ends are inclusive. Coordinates are 16-bit here, since 320 doesn't fit in 8 bits. */
void mk_ili9341_set_window(uint16_t hor_start, uint16_t hor_end,
	uint16_t vert_start, uint16_t vert_end);

void mk_ili9341_write_pixels(const uint16_t *pixels, size_t nmemb);
void mk_ili9341_write_pixels_start(void);
void mk_ili9341_write_pixels_end(void);
void mk_ili9341_display_control(bool invert, ili9341_color_mode_e colour_mode);

void mk_ili9341_sleep(bool toggle);

void mk_ili9341_exit(void);

void mk_ili9341_fill_rect(uint16_t x,uint16_t y,uint16_t w,uint16_t h,uint16_t color);

void mk_ili9341_fill(uint16_t color);

void mk_ili9341_pixel(uint16_t x,uint16_t y,uint16_t color);

void mk_ili9341_blit(const uint16_t *fbuf,uint16_t x,uint16_t y,uint16_t w,uint16_t h);

void mk_ili9341_get_letter(uint16_t *fbuf,char letter,uint16_t color,uint16_t bgcolor);

void mk_ili9341_text(const char *s,uint16_t x,uint16_t y,uint16_t color,uint16_t bgcolor);
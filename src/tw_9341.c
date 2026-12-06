/*
 * ILI9341 driver for RP2040-GB (320x240, landscape).
 *
 * An equivalent of the ILI9225 driver (mk_ili9225.c by Mahyar Koshkouei),
 * for anyone who ended up with an ILI9341 screen, whether by mistake or
 * because an ILI9225 wasn't available. The structure and the 8x8 font come
 * from that file. What's different on this chip:
 *  - The ILI9225 works with registers: a 16-bit index, then a 16-bit value.
 *    The ILI9341 works with commands: one byte for the command, then any
 *    number of parameter bytes. So commands go out with spi_write8() and
 *    pixels with spi_write16().
 *  - There are no gate scan or address registers. You pick a window
 *    (columns and rows) and the chip moves through it by itself as pixels
 *    come in.
 *  - Coordinates are 16-bit, because 320 doesn't fit in a byte.
 */
#include "tw_9341.h"
#include <assert.h>

/* Command codes, all from chapter 8 of the ILI9341 datasheet. */
#define CMD_SOFTW_RESET 0x01u

#define CMD_SLEEP_IN 0x10u
#define CMD_SLEEP_OUT 0x11u

#define CMD_INVRT_IN 0x21u
#define CMD_INVRT_OUT 0x20u
#define CMD_GAMMA_SET 0x26u
#define CMD_DISPLAY_OFF 0x28u
#define CMD_DISPLAY_ON 0x29u
#define CMD_COLUMN_ADDR_SET 0x2Au
#define CMD_PAGE_SET 0x2Bu
#define CMD_MEM_WR 0x2Cu
#define CMD_MADCTL 0x36u
#define CMD_VERTICAL_SCRL 0x37u
#define CMD_IDLE_OFF 0x38u
#define CMD_IDLE_ON 0x39u
#define CMD_PIXEL_FMT 0x3Au
#define CMD_FRAME_RATE 0xB1u
#define CMD_DISPLAY_CTL 0xB6u

#define CMD_POW_CTL_1 0xC0u
#define CMD_POW_CTL_2 0xC1u

#define CMD_VCOM_1 0xC5u
#define CMD_VCOM_2 0xC7u

#define CMD_GAMMA_CORRECTION_POS 0xE0u
#define CMD_GAMMA_CORRECTION_NEG 0xE1u

/* Sends a command and then its parameters (if any).
 * D/C is low for the command byte and high for the parameters. CS goes back
 * up at the end so each command is its own transfer. */
static void send_cmd(uint8_t cmd, const uint8_t* args, int argc) {
    mk_ili9341_set_cs(0);
    mk_ili9341_set_dc(0); //next byte is a command
    mk_ili9341_spi_write8(&cmd, 1); //sending single command byte
    if(argc > 0) {
        mk_ili9341_set_dc(1);
        mk_ili9341_spi_write8(args, argc);
        
    }
    mk_ili9341_set_cs(1);
}

/* Shortcut for commands with no parameters. */
static void send_cmd_paramless(uint8_t cmd) {
    send_cmd(cmd, NULL, 0);
}

/* Init sequence, taken from Adafruit's Adafruit_ILI9341 library (MIT).
 * Each entry is: command, parameter count, parameters. If bit 7 of the count
 * is set, wait 150 ms afterwards. A lone 0x00 ends the table. */
static const uint8_t initcmd[] = {
  0xEF, 3, 0x03, 0x80, 0x02,               // Vendor power/timing setup
  0xCF, 3, 0x00, 0xC1, 0x30,               // Power control B
  0xED, 4, 0x64, 0x03, 0x12, 0x81,         // Power on sequence control
  0xE8, 3, 0x85, 0x00, 0x78,               // Driver timing control A
  0xCB, 5, 0x39, 0x2C, 0x00, 0x34, 0x02,   // Power control A
  0xF7, 1, 0x20,                           // Pump ratio control
  0xEA, 2, 0x00, 0x00,                     // Driver timing control B
  CMD_POW_CTL_1     , 1, 0x23,             // Power control VRH[5:0]
  CMD_POW_CTL_2     , 1, 0x10,             // Power control SAP[2:0];BT[3:0]
  CMD_VCOM_1        , 2, 0x3e, 0x28,       // VCM control
  CMD_VCOM_2        , 1, 0x86,             // VCM control 2
  CMD_MADCTL           , 1, MADCTL_ORIENT,// Orientation (landscape)
  CMD_VERTICAL_SCRL , 1, 0x00,             // Vertical scroll zero
  CMD_PIXEL_FMT     , 1, 0x55,             // 16 bits per pixel
  CMD_FRAME_RATE    , 2, 0x00, 0x18,       // Frame rate
  CMD_DISPLAY_CTL   , 3, 0x08, 0x82, 0x27, // Display function control
  0xF2, 1, 0x00,                           // 3Gamma function disable
  CMD_GAMMA_SET     , 1, 0x01,             // Gamma curve selected
  CMD_GAMMA_CORRECTION_POS, 15, 0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08,
    0x4E, 0xF1, 0x37, 0x07, 0x10, 0x03, 0x0E, 0x09, 0x00,
  CMD_GAMMA_CORRECTION_NEG, 15, 0x00, 0x0E, 0x14, 0x03, 0x11, 0x07,
    0x31, 0xC1, 0x48, 0x08, 0x0F, 0x0C, 0x31, 0x36, 0x0F,
  CMD_INVRT_OUT     , 0,                   // Inversion off
  CMD_SLEEP_OUT     , 0x80,                // Exit sleep, then wait
  CMD_DISPLAY_ON    , 0x80,                // Display on, then wait
  0x00                                     // End of list
};

/* Resets the chip, then sends everything in initcmd. The chip needs a short
 * wait after reset and after sleep out before it listens again. */
unsigned mk_ili9341_init(void) {
    mk_ili9341_set_rst(1);
    mk_ili9341_set_cs(1);
    mk_ili9341_set_dc(1);
    mk_ili9341_set_led(0); //keep the backlight off so you don't see garbage while it starts
    mk_ili9341_delay_ms(1);

    mk_ili9341_set_rst(0);
    mk_ili9341_delay_ms(10);
    mk_ili9341_set_rst(1);
    mk_ili9341_delay_ms(120); //chip ignores commands for a while after reset
    send_cmd_paramless(CMD_SOFTW_RESET); //in case RST isn't wired on your board
    mk_ili9341_delay_ms(150);

    //loop over a potential n commands, acquire params, send and move the ptr
    const uint8_t* hunter = initcmd;
    while(*hunter != 0x00){
        uint8_t cmd_byte = *hunter++;
        uint8_t count_byte = *hunter++;
        uint8_t param_count = count_byte & 0x7F;
        send_cmd(cmd_byte, hunter, param_count);
        hunter += param_count;
        if(count_byte & 0x80)   mk_ili9341_delay_ms(150);
    }

    mk_ili9341_set_window(0, SCREEN_SIZE_X-1, 0, SCREEN_SIZE_Y-1);

    mk_ili9341_set_led(1);

    return 0;
}

/* Picks the area that pixel writes will fill (landscape coordinates).
 * Both ends are inclusive. This does the job of the ILI9225's window and
 * address registers. Every memory write starts again at the window's
 * top-left. */
void mk_ili9341_set_window(uint16_t hor_start, uint16_t hor_end,
	uint16_t vert_start, uint16_t vert_end)
{
	assert(hor_start <= hor_end);
	assert(hor_end < SCREEN_SIZE_X);
	assert(vert_start <= vert_end);
	assert(vert_end < SCREEN_SIZE_Y);

    //each of these takes start and end as high byte, low byte
    const uint8_t x_buff[4] = {
        (hor_start>>8), (hor_start & 0xFF),
        (hor_end>>8), (hor_end & 0xFF)
    };

    send_cmd(CMD_COLUMN_ADDR_SET, x_buff, 4);

    const uint8_t y_buff[4] = {
        (vert_start>>8), (vert_start & 0xFF),
        (vert_end>>8), (vert_end & 0xFF)
    };

    send_cmd(CMD_PAGE_SET, y_buff, 4);


}

/* Writes pixels into the current window, starting from its top-left. */
void mk_ili9341_write_pixels(const uint16_t *pixels, size_t nmemb) {
   assert(pixels != NULL && nmemb > 0);
   mk_ili9341_write_pixels_start();
   mk_ili9341_spi_write16(pixels, nmemb);
   mk_ili9341_write_pixels_end();

}

/* Starts a memory write and leaves CS low on purpose, so pixels can be
 * streamed with spi_write16(). Sending any other command stops the write. */
void mk_ili9341_write_pixels_start(void) {
    const uint8_t memWr = CMD_MEM_WR;
    mk_ili9341_set_cs(0);
    mk_ili9341_set_dc(0);
    mk_ili9341_spi_write8(&memWr, 1);
    mk_ili9341_set_dc(1);
}
void mk_ili9341_write_pixels_end(void) {
    mk_ili9341_set_cs(1);
}

/* Fills a rectangle (clipped to the screen), one row per SPI call. */
void mk_ili9341_fill_rect(uint16_t x,uint16_t y,uint16_t w,uint16_t h,uint16_t color) {
    if(w == 0 || h == 0 || x >= SCREEN_SIZE_X || y >= SCREEN_SIZE_Y) return;

    if(x+w > SCREEN_SIZE_X ) w = SCREEN_SIZE_X - x;
    if(y+h > SCREEN_SIZE_Y ) h = SCREEN_SIZE_Y - y;

    static uint16_t temp_buff[SCREEN_SIZE_X];
    for(uint16_t i = 0; i < w; i++) {temp_buff[i] = color;}

    mk_ili9341_set_window(x, x+w-1, y, y+h-1);
    mk_ili9341_write_pixels_start();

    for(uint16_t j = 0; j < h; j++) {        
        mk_ili9341_spi_write16(temp_buff, w);
    }
    mk_ili9341_write_pixels_end();

}

void mk_ili9341_fill(uint16_t color) {
    mk_ili9341_fill_rect(0,0,SCREEN_SIZE_X, SCREEN_SIZE_Y, color);
}

void mk_ili9341_pixel(uint16_t x,uint16_t y,uint16_t color) {
        if(x >= SCREEN_SIZE_X || y >= SCREEN_SIZE_Y) return;
        mk_ili9341_set_window(x, x, y, y);
        mk_ili9341_write_pixels(&color, 1);
}

/* Draws a w*h RGB565 buffer with its top-left corner at x,y. */
void mk_ili9341_blit(const uint16_t *fbuf,uint16_t x,uint16_t y,uint16_t w,uint16_t h) {
    mk_ili9341_set_window(x, x+w-1, y, y+h-1);
    mk_ili9341_write_pixels(fbuf, ((size_t)w*(size_t)h));
}

/* The 8x8 font, copied as is from mk_ili9225.c. Nothing here is display
 * specific. */
void mk_ili9341_get_letter(uint16_t *fbuf,char l,uint16_t color,uint16_t bgcolor) {
	uint8_t letter[8];
	uint8_t row;
	
	switch(l)
	{
		case 'a':
		case 'A':
		{
			const uint8_t letter_[8]={0b00111100,
						              0b01100110,
						              0b01100110,
						              0b01111110,
						              0b01100110,
						              0b01100110,
						              0b01100110,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case 'b':
		case 'B':
		{
			const uint8_t letter_[8]={0b01111100,
						              0b01100110,
						              0b01100110,
						              0b01111100,
						              0b01100110,
						              0b01100110,
						              0b01111100,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'c':
		case 'C':
		{
			const uint8_t letter_[8]={0b00011110,
						              0b00110000,
						              0b01100000,
						              0b01100000,
						              0b01100000,
						              0b00110000,
						              0b00011110,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'd':
		case 'D':
		{
			const uint8_t letter_[8]={0b01111000,
						              0b01101100,
						              0b01100110,
						              0b01100110,
						              0b01100110,
						              0b01101100,
						              0b01111000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'e':
		case 'E':
		{
			const uint8_t letter_[8]={0b01111110,
						              0b01100000,
						              0b01100000,
						              0b01111000,
						              0b01100000,
						              0b01100000,
						              0b01111110,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'f':
		case 'F':
		{
			const uint8_t letter_[8]={0b01111110,
						              0b01100000,
						              0b01100000,
						              0b01111000,
						              0b01100000,
						              0b01100000,
						              0b01100000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'g':
		case 'G':
		{
			const uint8_t letter_[8]={0b00111100,
						              0b01100110,
						              0b01100000,
						              0b01101110,
						              0b01100110,
						              0b01100110,
						              0b00111110,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'h':
		case 'H':
		{
			const uint8_t letter_[8]={0b01100110,
						              0b01100110,
						              0b01100110,
						              0b01111110,
						              0b01100110,
						              0b01100110,
						              0b01100110,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'i':
		case 'I':
		{
			const uint8_t letter_[8]={0b00111100,
						              0b00011000,
						              0b00011000,
						              0b00011000,
						              0b00011000,
						              0b00011000,
						              0b00111100,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'j':
		case 'J':
		{
			const uint8_t letter_[8]={0b00000110,
						              0b00000110,
						              0b00000110,
						              0b00000110,
						              0b00000110,
						              0b01100110,
						              0b00111100,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'k':
		case 'K':
		{
			const uint8_t letter_[8]={0b11000110,
						              0b11001100,
						              0b11011000,
						              0b11110000,
						              0b11011000,
						              0b11001100,
						              0b11000110,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'l':
		case 'L':
		{
			const uint8_t letter_[8]={0b01100000,
						              0b01100000,
						              0b01100000,
						              0b01100000,
						              0b01100000,
						              0b01100000,
						              0b01111110,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'm':
		case 'M':
		{
			const uint8_t letter_[8]={0b11000110,
						              0b11101110,
						              0b11111110,
						              0b11010110,
						              0b11000110,
						              0b11000110,
						              0b11000110,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'n':
		case 'N':
		{
			const uint8_t letter_[8]={0b11000110,
						              0b11100110,
						              0b11110110,
						              0b11011110,
						              0b11001110,
						              0b11000110,
						              0b11000110,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'o':
		case 'O':
		{
			const uint8_t letter_[8]={0b00111100,
						              0b01100110,
						              0b01100110,
						              0b01100110,
						              0b01100110,
						              0b01100110,
						              0b00111100,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'p':
		case 'P':
		{
			const uint8_t letter_[8]={0b01111100,
						              0b01100110,
						              0b01100110,
						              0b01111100,
						              0b01100000,
						              0b01100000,
						              0b01100000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'q':
		case 'Q':
		{
			const uint8_t letter_[8]={0b01111000,
						              0b11001100,
						              0b11001100,
						              0b11001100,
						              0b11001100,
						              0b11011100,
						              0b01111110,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'r':
		case 'R':
		{
			const uint8_t letter_[8]={0b01111100,
						              0b01100110,
						              0b01100110,
						              0b01111100,
						              0b01101100,
						              0b01100110,
						              0b01100110,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 's':
		case 'S':
		{
			const uint8_t letter_[8]={0b00111100,
						              0b01100110,
						              0b01110000,
						              0b00111100,
						              0b00001110,
						              0b01100110,
						              0b00111100,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 't':
		case 'T':
		{
			const uint8_t letter_[8]={0b01111110,
						              0b00011000,
						              0b00011000,
						              0b00011000,
						              0b00011000,
						              0b00011000,
						              0b00011000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'u':
		case 'U':
		{
			const uint8_t letter_[8]={0b01100110,
						              0b01100110,
						              0b01100110,
						              0b01100110,
						              0b01100110,
						              0b01100110,
						              0b00111100,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'v':
		case 'V':
		{
			const uint8_t letter_[8]={0b01100110,
						              0b01100110,
						              0b01100110,
						              0b01100110,
						              0b00111100,
						              0b00111100,
						              0b00011000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'w':
		case 'W':
		{
			const uint8_t letter_[8]={0b11000110,
						              0b11000110,
						              0b11000110,
						              0b11010110,
						              0b11111110,
						              0b11101110,
						              0b11000110,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'x':
		case 'X':
		{
			const uint8_t letter_[8]={0b11000011,
						              0b01100110,
						              0b00111100,
						              0b00011000,
						              0b00111100,
						              0b01100110,
						              0b11000011,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'y':
		case 'Y':
		{
			const uint8_t letter_[8]={0b11000011,
						              0b01100110,
						              0b00111100,
						              0b00011000,
						              0b00011000,
						              0b00011000,
						              0b00011000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case 'z':
		case 'Z':
		{
			const uint8_t letter_[8]={0b11111110,
						              0b00001100,
						              0b00011000,
						              0b00110000,
						              0b01100000,
						              0b11000000,
						              0b11111110,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case '-':
		{
			const uint8_t letter_[8]={0b00000000,
						              0b00000000,
						              0b00000000,
									  0b01111110,
						              0b00000000,
						              0b00000000,
						              0b00000000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case '(':
		case '[':
		case '{':
		{
			const uint8_t letter_[8]={0b00001100,
						              0b00011000,
						              0b00110000,
									  0b00110000,
						              0b00110000,
						              0b00011000,
						              0b00001100,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

        case ')':
		case ']':
		case '}':
		{
			const uint8_t letter_[8]={0b00110000,
						              0b00011000,
						              0b00001100,
									  0b00001100,
						              0b00001100,
						              0b00011000,
						              0b00110000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case ',':
		{
			const uint8_t letter_[8]={0b00000000,
						              0b00000000,
						              0b00000000,
									  0b00000000,
						              0b00000000,
						              0b00011000,
						              0b00011000,
						              0b00110000};
			memcpy(letter,letter_,8);
			break;
		}

		case '.':
		{
			const uint8_t letter_[8]={0b00000000,
						              0b00000000,
						              0b00000000,
									  0b00000000,
						              0b00000000,
						              0b00011000,
						              0b00011000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case '!':
		{
			const uint8_t letter_[8]={0b00011000,
						              0b00011000,
						              0b00011000,
									  0b00011000,
						              0b00011000,
						              0b00000000,
						              0b00011000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case '&':
		{
			const uint8_t letter_[8]={0b00111000,
						              0b01101100,
						              0b01101000,
									  0b01110110,
						              0b11011100,
						              0b11001110,
						              0b01111011,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case '\'':
		{
			const uint8_t letter_[8]={0b00011000,
						              0b00011000,
						              0b00110000,
									  0b00000000,
						              0b00000000,
						              0b00000000,
						              0b00000000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case '0':
		{
			const uint8_t letter_[8]={0b00111100,
						              0b01100110,
						              0b01101110,
									  0b01111110,
						              0b01110110,
						              0b01100110,
						              0b00111100,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case '1':
		{
			const uint8_t letter_[8]={0b00011000,
						              0b00111000,
						              0b01111000,
									  0b00011000,
						              0b00011000,
						              0b00011000,
						              0b00011000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case '2':
		{
			const uint8_t letter_[8]={0b00111100,
						              0b01100110,
						              0b00000110,
									  0b00001100,
						              0b00011000,
						              0b00110000,
						              0b01111110,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case '3':
		{
			const uint8_t letter_[8]={0b00111100,
						              0b01100110,
						              0b00000110,
									  0b00011100,
						              0b00000110,
						              0b01100110,
						              0b00111100,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case '4':
		{
			const uint8_t letter_[8]={0b00011100,
						              0b00111100,
						              0b01101100,
									  0b11001100,
						              0b11111110,
						              0b00001100,
						              0b00001100,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case '5':
		{
			const uint8_t letter_[8]={0b01111110,
						              0b01100000,
						              0b01111100,
									  0b00000110,
						              0b00000110,
						              0b01100110,
						              0b00111100,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case '6':
		{
			const uint8_t letter_[8]={0b00011100,
						              0b00110000,
						              0b01100000,
									  0b01111100,
						              0b01100110,
						              0b01100110,
						              0b00111100,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case '7':
		{
			const uint8_t letter_[8]={0b01111110,
						              0b00000110,
						              0b00000110,
									  0b00001100,
						              0b00011000,
						              0b00011000,
						              0b00011000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case '8':
		{
			const uint8_t letter_[8]={0b00111100,
						              0b01100110,
						              0b01100110,
									  0b00111100,
						              0b01100110,
						              0b01100110,
						              0b00111100,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		case '9':
		{
			const uint8_t letter_[8]={0b00111100,
						              0b01100110,
						              0b01100110,
									  0b00111110,
						              0b00000110,
						              0b00001100,
						              0b00111000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}

		default:
		{
			const uint8_t letter_[8]={0b00000000,
						              0b00000000,
						              0b00000000,
						              0b00000000,
						              0b00000000,
						              0b00000000,
						              0b00000000,
						              0b00000000};
			memcpy(letter,letter_,8);
			break;
		}
	}

	for(uint8_t y=0;y<8;y++) {
		row=letter[y];
		for(uint8_t x=0;x<8;x++) {
			if(row & 128) {
				fbuf[y*8+x]=color;
			} else {
				fbuf[y*8+x]=bgcolor;
			}
			row=row<<1;
		}
	}
}

void mk_ili9341_text(const char *s,uint16_t x,uint16_t y,uint16_t color,uint16_t bgcolor) {
    uint16_t text_buff[64] = {0};
    if((y+8)> SCREEN_SIZE_Y) return;
    const char *h = s;
    while(*h != '\0') {
        if(x+8 > SCREEN_SIZE_X) return;
        mk_ili9341_get_letter(text_buff, *(h++), color, bgcolor);
        mk_ili9341_blit(text_buff, x, y, 8, 8);
        x+=8;
    }
}

/* Inversion and 8-colour idle mode. The ILI9225 needs inversion on to look
 * right, but the ILI9341 usually wants it off. */
void mk_ili9341_display_control(bool invert, ili9341_color_mode_e colour_mode) {
    send_cmd_paramless((invert == 1)? CMD_INVRT_IN : CMD_INVRT_OUT);
    send_cmd_paramless((colour_mode == 1)? CMD_IDLE_ON : CMD_IDLE_OFF);
}

/* true: backlight off, sleep in. false: sleep out, backlight on.
 * Wait 120 ms before sending another sleep command either way. */
void mk_ili9341_sleep(bool toggle) {
    if(toggle == 1) {
        mk_ili9341_set_led(0);
        send_cmd_paramless(CMD_SLEEP_IN);
        mk_ili9341_delay_ms(120);
    } else {
        send_cmd_paramless(CMD_SLEEP_OUT);
        mk_ili9341_delay_ms(120);
        mk_ili9341_set_led(1);
    }
}

void mk_ili9341_exit(void) {
    mk_ili9341_set_led(0);
    send_cmd_paramless(CMD_DISPLAY_OFF);
}
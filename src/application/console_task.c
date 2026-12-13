#include <platform.h>
#include <console_task.h>
#include <fifo.h>
#include <log.h>
#include <ccu.h>
#include <de.h>
#include <gr.h>
#include <g2d.h>
#ifdef CONFIG_CONSOLE_FONT_8X8
#include <font8x8_basic.h>
#else
#include <font16x16.h>
#endif
#include <stdlib.h>
#include <string.h>
#include <tinyprintf.h>
#include <lcd.h>
#include <display_task.h>
#include <thermal.h>
#include <axp228.h>
#ifdef CONFIG_USE_SCHEDULER
#include <scheduler.h>
#endif
#ifdef CONFIG_USE_AUDIO
#include <audio.h>
#endif

#define BG_COLOR_1 0x0f00004f
#define FONT_COLOR_1 0xd0ffc020     /* amber, retro terminal, 82% over wallpaper */
#define STRING_BUFF_SIZE 3000
#define NEW_LINE_BUFF_SIZE 300
#define FB_MULTIPLY 2


struct fifo_t console_new_line_buf_fifo;
struct fifo_t console_string_buf_fifo;
uint8_t *console_string_buf;
uint32_t *console_new_line_buf;
uint8_t *font_buffer;
uint8_t *console_framebuffer; 
uint8_t *statusbar_framebuffer; 

/* Console font, CONFIG_CONSOLE_FONT_8X8 for small LCD. The two fonts keep
 * the left pixel in a different bit. */
#ifdef CONFIG_CONSOLE_FONT_8X8
#define FONT_SIZE 8
static int font_pixel(int c, int x, int y)
{
    return font8x8_basic[c][y] & (1 << x);                  /* bit 0 = left */
}
#else
#define FONT_SIZE 16
static int font_pixel(int c, int x, int y)
{
    return font16x16[c][y * 2 + x / 8] & (0x80 >> (x % 8)); /* bit 7 = left */
}
#endif

/* status bar text inside the 16 px above its line, centred */
#define STATUSBAR_TEXT_Y ((16 - FONT_SIZE) / 2)

static const uint16_t ch_size = FONT_SIZE;
uint32_t w = 0;
uint32_t h = 0;
uint32_t w_margin = FONT_SIZE;
uint32_t h_margin = 32;
uint32_t shift_x = 0; 
uint32_t shift_y = 0;
uint32_t col_num = 0;
uint32_t row_num = 0;
uint32_t row_num_max = 0;

int console_task_init_done = 0;

/* Visible window in the 2x tall console buffer (scroll position) */
static void *console_window;

#define STATUSBAR_PERIOD_MS   100     /* status bar refresh, battery read over TWI */

/* Background fill of a w-wide buffer area by G2D */
static void console_fill(void *fb, uint32_t x, uint32_t y, uint32_t fw, uint32_t fh)
{
    struct g2d_rect_t r = { fb, w, x, y, fw, fh };

    if (g2d_fill(&r, BG_COLOR_1))
        LOG_E("console: fill failed");
}

void console_task_init(void)
{
    timing_t timing = LCD_get_param();
    w = timing.lcd_scale_h;
    h = timing.lcd_scale_w;

    col_num = (w - w_margin * 2) / ch_size; // margin left and right
    row_num = (h - h_margin) / ch_size; // margin only top
    row_num_max = row_num * FB_MULTIPLY;

    console_string_buf =  malloc(STRING_BUFF_SIZE);
    console_new_line_buf =  malloc(NEW_LINE_BUFF_SIZE * sizeof(uint32_t));

    console_framebuffer =  aligned_alloc(16, w * h * 4 * FB_MULTIPLY);
    console_fill(console_framebuffer, 0, 0, w, h * FB_MULTIPLY);
    console_window = console_framebuffer;
    display_set_framebuffer(console_window, NULL, NULL);

    fifo_init(&console_string_buf_fifo, console_string_buf, sizeof(uint8_t), STRING_BUFF_SIZE);
    fifo_init(&console_new_line_buf_fifo, console_new_line_buf, sizeof(uint32_t), NEW_LINE_BUFF_SIZE);

    console_new_line_buf_write((uint32_t)(uintptr_t) console_framebuffer);
    console_render_font_buffer();
    console_task_init_done = 1;
}

int console_task_init_finish(void)
{
    return console_task_init_done;
}

void console_render_font_buffer(void)
{
    font_buffer = aligned_alloc(16, ch_size * ch_size * 4 * 128);

    for (int i = 0; i < 128; i++)
    {        
        int offset = i * ch_size * ch_size * 4;
        for (int y = 0; y < ch_size; y++) {
            for (int x = 0; x < ch_size; x++) {
                    if(font_pixel(i, x, y))
                        *(volatile uint32_t *)((uintptr_t) font_buffer + 4 * (y*ch_size + x) + offset) = FONT_COLOR_1;
                    else
                        *(volatile uint32_t *)((uintptr_t) font_buffer + 4 * (y*ch_size + x) + offset) = BG_COLOR_1;
            }
        }        
    }
}

void console_render_char(uint8_t symbol, int32_t shift_x, int32_t shift_y, void *fb)
{
    int offset = symbol * ch_size * ch_size * 4;
    int offset_y = shift_y + h_margin;
    int offset_x = shift_x + w_margin;

    for (int y = 0; y < ch_size; y++) {
        for (int x = 0; x < ch_size; x += 2) {
            *(volatile uint64_t *)((uintptr_t) fb + 4 * ((y + offset_y) * w + x + offset_x)) = 
            *(volatile uint64_t *)((uintptr_t) font_buffer + 4 * (y*ch_size + x) + offset);
        }
    }
}

uint32_t console_fb_addr(void){
    return (uint32_t)(uintptr_t)(console_framebuffer + 4 * (shift_y * w + shift_x));
}

uint32_t max_col_num;

void console_clean_row(uint32_t shift_x, uint32_t shift_y)
{
    int offset_y = shift_y + h_margin;
    int offset_x = shift_x + w_margin;
    max_col_num = MAX(max_col_num, shift_x); //remember max row width

    /* even width: same pixels as the former 2-pixel CPU loop */
    uint32_t cw = (max_col_num - shift_x + 1) & ~1u;
    if (cw)
        console_fill(console_framebuffer, offset_x, offset_y, cw, ch_size);
}

/* Interrupts off around a FIFO write: several writers (tasks, USB, UART)
 * must not be preempted between taking the slot and moving the index */
static inline uint64_t fifo_lock(void)
{
    return csr_read_clr_bits_mstatus(MSTATUS_MIE_BIT_MASK) & MSTATUS_MIE_BIT_MASK;
}

static inline void fifo_unlock(uint64_t mie)
{
    csr_set_bits_mstatus(mie);
}

void console_string_buf_write(uint8_t ch)
{
    uint64_t mie = fifo_lock();
    uint8_t * write_addr = fifo_get_write_addr(&console_string_buf_fifo);
    *write_addr = ch;
    fifo_write_done(&console_string_buf_fifo);
    fifo_unlock(mie);
}

uint8_t console_string_buf_read(void)
{
    uint32_t * read_addr = fifo_get_read_addr(&console_string_buf_fifo);
    fifo_read_done(&console_string_buf_fifo);
    return *read_addr;
}

void console_new_line_buf_write(uint32_t elem)
{
    uint32_t * write_addr = fifo_get_write_addr(&console_new_line_buf_fifo);
    *write_addr = elem;
    fifo_write_cyclic_done(&console_new_line_buf_fifo);
}

uint32_t console_new_line_buf_read(int offset)
{
    uint32_t * write_addr;

    if(console_new_line_buf_fifo.write >= offset)
        write_addr = (uint32_t *)(((uintptr_t)console_new_line_buf_fifo.buffer + console_new_line_buf_fifo.write * console_new_line_buf_fifo.e_size) - (sizeof(uint32_t) * (offset)));
    else
        write_addr = (uint32_t *)(((uintptr_t)console_new_line_buf_fifo.buffer + console_new_line_buf_fifo.e_num  * console_new_line_buf_fifo.e_size) - (sizeof(uint32_t) * (offset - console_new_line_buf_fifo.write)));
    
    return *write_addr;
}

void console_render(void)
{
    if (!fifo_get_available(&console_string_buf_fifo))
        return;

    while(fifo_get_available(&console_string_buf_fifo))
    {
        char symbol = console_string_buf_read();

        if(symbol > 31 && symbol < 127) { //normal symbol
            console_render_char(symbol, shift_x, shift_y, console_framebuffer);

            //if buffer close to end then also copy to start of buffer
            if( (shift_y / ch_size) >= row_num_max - row_num + 1 ) {
                console_render_char(symbol, shift_x, shift_y - (ch_size * (row_num_max - row_num + 1)), console_framebuffer);
            }

            shift_x += ch_size;
        }
        
        if((symbol == '\b') && (shift_x > ch_size)) { //backspace
            shift_x -= ch_size; 
            console_render_char(' ', shift_x, shift_y, console_framebuffer);
        }

        if(symbol == '\033') while(console_string_buf_read() != 'm'); //skip color modifier
 
        if(symbol == '\r') shift_x = 0; //carriage return

        if( ((shift_x / ch_size) == col_num) || symbol == '\n') { //new line by row end
            
                console_clean_row(shift_x, shift_y); //clean after \n

            //if buffer close to end then also copy clean to start of buffer
            if( (shift_y / ch_size) >= row_num_max - row_num + 1 ) {
                console_clean_row(shift_x, shift_y - (ch_size * (row_num_max - row_num + 1)));
            }

            shift_x = 0; 
            shift_y += ch_size; 
            console_new_line_buf_write(console_fb_addr()); //save addr next row
        }

        if( (shift_y / ch_size) >= row_num ) { //end screen
            console_window = (void *)(uintptr_t)console_new_line_buf_read(row_num); // jump to second row addres
            if(shift_x == 0) console_clean_row(shift_x, shift_y); //clean previous row
        }

        if( (shift_y / ch_size) == row_num_max ) { //end buffer back to first screen
            shift_y = (row_num - 1) * ch_size;   
            console_new_line_buf_fifo.write = (row_num);
            if(shift_x == 0) console_clean_row(shift_x, shift_y);
            console_window = console_framebuffer;
            break;
        }
    }

    /* new content: display task rotates it to the screen */
    display_set_framebuffer(console_window, NULL, NULL);
}

void statusbar_init(void)
{
    timing_t timing = LCD_get_param();
    w = timing.lcd_scale_h;
    h = timing.lcd_scale_w;
    
    statusbar_framebuffer =  aligned_alloc(16, w * 20 * 4);
    console_fill(statusbar_framebuffer, 0, 0, w, 20);
    display_set_framebuffer(NULL, statusbar_framebuffer, NULL);
	gr_draw_hline_xyw(statusbar_framebuffer, w, h, /*x*/ 10, /*y*/ 18, /*ww*/ w - 20, FONT_COLOR_1);

    thermal_init();
}

void statusbar(void)
{
    static unsigned long t;
    static char prev[128];
    uint32_t statusbar_shift_x = 0;

    if (get_time_ms() - t < STATUSBAR_PERIOD_MS)
        return;
    t = get_time_ms();

    int num1,num2;
    char str_out1[20], str_out2[64];
    char vol[12] = "", cpu[12] = "";

#ifdef CONFIG_USE_AUDIO
    tfp_sprintf(vol, " Vol:%3d%%", audio_volume_get());
#endif
#ifdef CONFIG_USE_SCHEDULER
    tfp_sprintf(cpu, " CPU:%3d%%", scheduler_cpu_load());   /* not idle, last second */
#endif

#if defined(CONFIG_PLATFORM_DEVTERM) || defined(CONFIG_PLATFORM_UCONSOLE)
    int bat = axp_battery_get_soc(TWI0);
#else
    int bat = 0;    /* no AXP228 */
#endif
    int temp = 0;
    thermal_get_temp(&temp);

    num1 = tfp_sprintf(str_out1, "AWH Terminal");
    /* Disp: 80% Vol: 50% CPU:  7% Tem:45C Bat: 90% (Vol, CPU if built in) */
    num2 = tfp_sprintf(str_out2, "Disp:%3d%%%s%s Tem:%2dC Bat:%3d%%",
                       LCD_bl_get(), vol, cpu, temp, bat);

    /* one line of col_num chars: title left, status right, clipped to the screen
     * (Sipeed 272 px: 15 chars, status wins over title) */
    char line[128];
    int cols = MIN((int)col_num, (int)sizeof(line));

    for (int j = 0; j < cols; j++)
        line[j] = (j < num1) ? str_out1[j] : ' ';
    for (int j = 0; j < num2; j++)
        if (cols - num2 + j >= 0)
            line[cols - num2 + j] = str_out2[j];

    /* redraw only when the text changed */
    if (memcmp(line, prev, cols) == 0)
        return;
    memcpy(prev, line, cols);

    for (int j = 0; j < cols; j++)
    {
        console_render_char(line[j], statusbar_shift_x, STATUSBAR_TEXT_Y - h_margin, statusbar_framebuffer);
        statusbar_shift_x += ch_size;
    }
    display_set_framebuffer(NULL, statusbar_framebuffer, NULL);
}

//load test

void console_fill_string_init(void)
{
    for(int i = 1; i < 300;i++){

        char str_out[70];
        int num = tfp_sprintf(str_out, "String %d \n", i);

        for(int j = 0; j < num; j++)
        {
            console_string_buf_write(str_out[j]);
        }
        
    }
}

int str_a = 1;
int str_b = 0;
unsigned long ms2;

void console_fill_string(void)
{
    if (get_time_ms() > ms2 + 5)
    {
        ms2 = get_time_ms();

        if(str_a < 1000){

            char str_out[70];
            int num = tfp_sprintf(str_out, "String %d \n", str_a);

            if(str_b < num)
            {
                console_string_buf_write(str_out[str_b]);
                str_b++;
            }
            else 
            {
                str_b = 0;
                str_a++;
            }
        }
    }
}

#define BUFF_SIZE 100

struct fifo_t keyboard_fifo;
struct fifo_t mouse_fifo;
struct fifo_t joystick_fifo;
uint8_t keyboard_buf[BUFF_SIZE];
uint8_t mouse_buf[BUFF_SIZE];
uint8_t joystick_buf[BUFF_SIZE];

void console_task_inputs_init(void)
{
	fifo_init(&keyboard_fifo, keyboard_buf, sizeof(uint8_t), BUFF_SIZE);
    fifo_init(&mouse_fifo, mouse_buf, sizeof(uint8_t), BUFF_SIZE);
	fifo_init(&joystick_fifo, joystick_buf, sizeof(uint8_t), BUFF_SIZE);
}

void keyboard_write(uint8_t ch)
{
    uint64_t mie = fifo_lock();
    uint8_t * write_addr = fifo_get_write_addr(&keyboard_fifo);
    *write_addr = ch;
    fifo_write_done(&keyboard_fifo);
    fifo_unlock(mie);
}

uint8_t keyboard_read(void)
{
    uint32_t * read_addr = fifo_get_read_addr(&keyboard_fifo);
    fifo_read_done(&keyboard_fifo);
    return *read_addr;
}

void joystick_write(uint8_t ch)
{
    uint64_t mie = fifo_lock();
    uint8_t * write_addr = fifo_get_write_addr(&joystick_fifo);
    *write_addr = ch;
    fifo_write_done(&joystick_fifo);
    fifo_unlock(mie);
}

uint8_t joystick_read(void)
{
    uint32_t * read_addr = fifo_get_read_addr(&joystick_fifo);
    fifo_read_done(&joystick_fifo);
    return *read_addr;
}

void perf(const char * str, void (*func)())
{
    unsigned long us;
    us = get_time_us();
    func();
    tfp_printf("%s: %d\n", str, (int)(get_time_us() - us));
}

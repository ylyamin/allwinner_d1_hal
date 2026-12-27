/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2021, Ha Thach (tinyusb.org)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 */

//#include "bsp/board_api.h"
#include <hid_app.h>
#include <uart.h>
#include <log.h>
#include <console_task.h>
#include <lcd.h>
#ifdef CONFIG_USE_AUDIO
#include <audio.h>
#endif

//--------------------------------------------------------------------+
// MACRO TYPEDEF CONSTANT ENUM DECLARATION
//--------------------------------------------------------------------+

// If your host terminal support ansi escape code such as TeraTerm
// it can be use to simulate mouse cursor movement within terminal
#define USE_ANSI_ESCAPE   0

#define MAX_REPORT  4

static uint8_t const keycode2ascii[128][2] =  { HID_KEYCODE_TO_ASCII_EXT };

// Each HID instance can has multiple reports
static struct
{
  uint8_t report_count;
  tuh_hid_report_info_t report_info[MAX_REPORT];
}hid_info[CFG_TUH_HID];

static void process_kbd_report(hid_keyboard_report_t const *report);
static void process_mouse_report(hid_mouse_report_t const * report);
static void process_joystick_report(hid_joystick_report_t const * report, uint16_t len);
static void process_generic_report(uint8_t dev_addr, uint8_t instance, uint8_t const* report, uint16_t len);

void hid_app_task(void)
{
  // nothing to do
}

//--------------------------------------------------------------------+
// TinyUSB Callbacks
//--------------------------------------------------------------------+

// Invoked when device with hid interface is mounted
// Report descriptor is also available for use. tuh_hid_parse_report_descriptor()
// can be used to parse common/simple enough descriptor.
// Note: if report descriptor length > CFG_TUH_ENUMERATION_BUFSIZE, it will be skipped
// therefore report_desc = NULL, desc_len = 0
void tuh_hid_mount_cb(uint8_t dev_addr, uint8_t instance, uint8_t const* desc_report, uint16_t desc_len)
{
  LOG_D("HID device address = %d, instance = %d is mounted", dev_addr, instance);

  // Interface protocol (hid_interface_protocol_enum_t)
  const char* protocol_str[] = { "None", "Keyboard", "Mouse" };
  uint8_t const itf_protocol = tuh_hid_interface_protocol(dev_addr, instance);

  LOG_D("HID Interface Protocol = %s", protocol_str[itf_protocol]);

  // By default host stack will use activate boot protocol on supported interface.
  // Therefore for this simple example, we only need to parse generic report descriptor (with built-in parser)
  if ( itf_protocol == HID_ITF_PROTOCOL_NONE )
  {
    //LOG_D("HID Report:");
    //for (uint32_t i = 0; i < desc_len; i++) small_printf("%02X ", *desc_report++);

    hid_info[instance].report_count = tuh_hid_parse_report_descriptor(hid_info[instance].report_info, MAX_REPORT, desc_report, desc_len);
    LOG_D("HID has %u reports", hid_info[instance].report_count);
  }

  // request to receive report
  // tuh_hid_report_received_cb() will be invoked when report is available
  if ( !tuh_hid_receive_report(dev_addr, instance) )
  {
    LOG_E("Error: cannot request to receive report");
  }
}

// Invoked when device with hid interface is un-mounted
void tuh_hid_umount_cb(uint8_t dev_addr, uint8_t instance)
{
  LOG_D("HID device address = %d, instance = %d is unmounted", dev_addr, instance);
}

// Invoked when received report from device via interrupt endpoint
void tuh_hid_report_received_cb(uint8_t dev_addr, uint8_t instance, uint8_t const* report, uint16_t len)
{
  uint8_t const itf_protocol = tuh_hid_interface_protocol(dev_addr, instance);

  switch (itf_protocol)
  {
    case HID_ITF_PROTOCOL_KEYBOARD:
      TU_LOG2("HID receive boot keyboard report");
      process_kbd_report( (hid_keyboard_report_t const*) report );
    break;

    case HID_ITF_PROTOCOL_MOUSE:
      TU_LOG2("HID receive boot mouse report");
      process_mouse_report( (hid_mouse_report_t const*) report );
    break;

    default:
      // Generic report requires matching ReportID and contents with previous parsed report info
      process_generic_report(dev_addr, instance, report, len);
    break;
  }

  // continue to request to receive report
  if ( !tuh_hid_receive_report(dev_addr, instance) )
  {
    LOG_E("Error: cannot request to receive report");
  }
}

//--------------------------------------------------------------------+
// Keyboard
//--------------------------------------------------------------------+

// look up new key in previous keys
static inline bool find_key_in_report(hid_keyboard_report_t const *report, uint8_t keycode)
{
  for(uint8_t i=0; i<6; i++)
  {
    if (report->keycode[i] == keycode)  return true;
  }

  return false;
}

/* Last keyboard report: the keys held now. For games (NES buttons): the
 * keyboard fifo gets only presses, no releases */
static hid_keyboard_report_t held_report;

bool hid_key_held(uint8_t keycode)
{
  return keycode && find_key_in_report(&held_report, keycode);
}

static void process_kbd_report(hid_keyboard_report_t const *report)
{
  held_report = *report;

  static hid_keyboard_report_t prev_report = { 0, 0, {0} }; // previous report to check key released

  //------------- example code ignore control (non-printable) key affects -------------//
  for(uint8_t i=0; i<6; i++)
  {
    if ( report->keycode[i] )
    {
      if ( find_key_in_report(&prev_report, report->keycode[i]) )
      {
        // exist in previous report means the current key is holding
      }else
      {
        // not existed in previous report means the current key is pressed

        /* '-' / '=' (DevTerm: F11 / F12 without Fn), also F11 / F12:
         * LCD brightness down / up by 10 %, at least 10 %; not typed */
        uint8_t key = report->keycode[i];
        if (key == HID_KEY_MINUS || key == HID_KEY_EQUAL ||
            key == HID_KEY_F11 || key == HID_KEY_F12)
        {
          int step = (key == HID_KEY_EQUAL || key == HID_KEY_F12) ? 10 : -10;
          LCD_bl_set(MAX(10, LCD_bl_get() + step));
          continue;
        }

        bool const is_shift = report->modifier & (KEYBOARD_MODIFIER_LEFTSHIFT | KEYBOARD_MODIFIER_RIGHTSHIFT);
        uint8_t ch = keycode2ascii[report->keycode[i]][is_shift ? 1 : 0];

        //uint8_t ch = report->keycode[i];
        //if (report->modifier & (KEYBOARD_MODIFIER_LEFTCTRL | KEYBOARD_MODIFIER_RIGHTCTRL)) ch = HID_KEY_CONTROL_RIGHT;
        keyboard_write(ch);
      }
    }
    // TODO example skips key released
  }

  prev_report = *report;
}

//--------------------------------------------------------------------+
// Mouse
//--------------------------------------------------------------------+

void cursor_movement(int8_t x, int8_t y, int8_t wheel)
{
#if USE_ANSI_ESCAPE
  // Move X using ansi escape
  if ( x < 0)
  {
    LOG_D(ANSI_CURSOR_BACKWARD(%d), (-x)); // move left
  }else if ( x > 0)
  {
    LOG_D(ANSI_CURSOR_FORWARD(%d), x); // move right
  }

  // Move Y using ansi escape
  if ( y < 0)
  {
    LOG_D(ANSI_CURSOR_UP(%d), (-y)); // move up
  }else if ( y > 0)
  {
    LOG_D(ANSI_CURSOR_DOWN(%d), y); // move down
  }

  // Scroll using ansi escape
  if (wheel < 0)
  {
    LOG_D(ANSI_SCROLL_UP(%d), (-wheel)); // scroll up
  }else if (wheel > 0)
  {
    LOG_D(ANSI_SCROLL_DOWN(%d), wheel); // scroll down
  }

  LOG_D("");
#else
  //LOG_I("(%d %d %d)", x, y, wheel);
#endif
}

static void process_mouse_report(hid_mouse_report_t const * report)
{
  static hid_mouse_report_t prev_report = { 0 };

  //------------- button state  -------------//
  uint8_t button_changed_mask = report->buttons ^ prev_report.buttons;
  if ( button_changed_mask & report->buttons)
  {
/*     LOG_D(" %c%c%c ",
       report->buttons & MOUSE_BUTTON_LEFT   ? 'L' : '-',
       report->buttons & MOUSE_BUTTON_MIDDLE ? 'M' : '-',
       report->buttons & MOUSE_BUTTON_RIGHT  ? 'R' : '-'); */

    if (report->buttons & MOUSE_BUTTON_LEFT) keyboard_write(HID_KEY_CONTROL_RIGHT);
  }

  //------------- cursor movement -------------//
  cursor_movement(report->x, report->y, report->wheel);
}

static void process_joystick_report(hid_joystick_report_t const * report, uint16_t len)
{
  joystick_out_t joystick_out;
  if (len == 12)
  {
    joystick_out.bit.button_x = (report->Buttons & (uint32_t)JOYSTICK_BUTTON_X) ? 1 : 0;
    joystick_out.bit.button_a = (report->Buttons & (uint32_t)JOYSTICK_BUTTON_A) ? 1 : 0;
    joystick_out.bit.button_b = (report->Buttons & (uint32_t)JOYSTICK_BUTTON_B) ? 1 : 0;
    joystick_out.bit.button_y = (report->Buttons & (uint32_t)JOYSTICK_BUTTON_Y) ? 1 : 0;
    joystick_out.bit.x_left  =  (report->X == X_LEFT)  ? 1 : 0;
    joystick_out.bit.x_right =  (report->X == X_RIGHT) ? 1 : 0;
    joystick_out.bit.y_up  =    (report->Y == Y_UP)    ? 1 : 0;
    joystick_out.bit.y_down =   (report->Y == Y_DOWN)  ? 1 : 0;
    joystick_write(joystick_out.byte);
  }
}
//--------------------------------------------------------------------+
// Generic Report
//--------------------------------------------------------------------+
static void process_generic_report(uint8_t dev_addr, uint8_t instance, uint8_t const* report, uint16_t len)
{
  (void) dev_addr;

  uint8_t const rpt_count = hid_info[instance].report_count;
  tuh_hid_report_info_t* rpt_info_arr = hid_info[instance].report_info;
  tuh_hid_report_info_t* rpt_info = NULL;

  if ( rpt_count == 1 && rpt_info_arr[0].report_id == 0)
  {
    // Simple report without report ID as 1st byte
    rpt_info = &rpt_info_arr[0];
  }else
  {
    // Composite report, 1st byte is report ID, data starts from 2nd byte
    uint8_t const rpt_id = report[0];

    // Find report id in the array
    for(uint8_t i=0; i<rpt_count; i++)
    {
      if (rpt_id == rpt_info_arr[i].report_id )
      {
        rpt_info = &rpt_info_arr[i];
        break;
      }
    }

    report++;
    len--;
  }

  if (!rpt_info)
  {
    LOG_E("Couldn't find report info !");
    return;
  }

  // For complete list of Usage Page & Usage checkout src/class/hid/hid.h. For examples:
  // - Keyboard                     : Desktop, Keyboard
  // - Mouse                        : Desktop, Mouse
  // - Gamepad                      : Desktop, Gamepad
  // - Consumer Control (Media Key) : Consumer, Consumer Control
  // - System Control (Power key)   : Desktop, System Control
  // - Generic (vendor)             : 0xFFxx, xx

  if ( rpt_info->usage_page == HID_USAGE_PAGE_DESKTOP )
  {
    switch (rpt_info->usage)
    {
      case HID_USAGE_DESKTOP_KEYBOARD:
        TU_LOG1("HID receive keyboard report");
        // Assume keyboard follow boot report layout
        process_kbd_report( (hid_keyboard_report_t const*) report );
      break;

      case HID_USAGE_DESKTOP_MOUSE:
        TU_LOG1("HID receive mouse report");
        // Assume mouse follow boot report layout
        process_mouse_report( (hid_mouse_report_t const*) report );
      break;

      case HID_USAGE_DESKTOP_JOYSTICK:
        TU_LOG1("HID receive joustic report");
        process_joystick_report( (hid_joystick_report_t const*) report , len);
      break;

      default: break;
    }
  }

#ifdef CONFIG_USE_AUDIO
  /* Keyboard volume key: Volume Down, Fn + Volume Up */
  if ( rpt_info->usage_page == HID_USAGE_PAGE_CONSUMER && len >= 2 )
  {
    uint16_t code = report[0] | (report[1] << 8);
    if (code == HID_USAGE_CONSUMER_VOLUME_INCREMENT)
      audio_volume(audio_volume_get() + 10);
    else if (code == HID_USAGE_CONSUMER_VOLUME_DECREMENT)
      audio_volume(audio_volume_get() - 10);
  }
#endif
}

#include <esp_http_client.h>
#include <esp_netif_sntp.h>
#include <esp_sntp.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <htcw_json.h>

#include <wifi_manager.hpp>

#include "custom_panel.h"
#include "gfx.hpp"
#include "panel.h"
#include "uix.hpp"

#define TELEGRAMA_IMPLEMENTATION
#include "telegrama.hpp"
#undef TELEGRAMA_IMPLEMENTATION

#define WIFI_SSID "qux"
#define WIFI_PSK "changeme"

#define NTP_SERVER "pool.ntp.org"

#define UTC_OFFSET -18000
#define DST_OFFSET 3600

using namespace gfx;
using namespace uix;
using namespace esp_idf;

static uix::display lcd;
static wifi_manager wifi;

// snprintf format strings
static const char* time_format_string = " %02d:%02d";
static const char* connecting_format_string = "Connecting...";
static const char* sync_time_format_string = "Sync Time...";

// storage for snprintf strings
static char time_string[15] = {0};

void panel_lcd_flush_complete(void) {
  // let UIX know the DMA transfer completed
  lcd.flush_complete();
}
static void uix_flush(const rect16& bounds, const void* bitmap, void* state) {
  // similar to LVGL
  panel_lcd_flush(bounds.x1, bounds.y1, bounds.x2, bounds.y2, (void*)bitmap);
}
using screen_t = uix::screen<rgb_pixel<LCD_BIT_DEPTH>>;

// native screen color
using scr_color_t = color<screen_t::pixel_type>;
// UIX color (rgba32)
using uix_color_t = color<uix_pixel>;

// fonts and screens
static tt_font small_text_font(telegrama, 12, font_size_units::px);
static tt_font large_text_font(telegrama, 16, font_size_units::px);
static tt_font clock_text_font(telegrama, 24, font_size_units::px);

static screen_t main_screen;
static screen_t loading_screen;

// control types
using label_t = uix::label<screen_t::control_surface_type>;
using icon_t = uix::image_box<screen_t::control_surface_type>;
using vlabel_t = uix::vlabel<screen_t::control_surface_type>;
using rect_t = uix::painter<screen_t::control_surface_type>;

label_t loading_label;
label_t time_label;
label_t menu_labels[4];
srect16 menu_positions[4];
rect_t active_label_rect;
uint8_t active_label_index = 0;

void fetch_data() {}

void draw_screen() {
  time_t now;
  struct tm current_time;
  time(&now);

  // adjust for our timezone
  now += UTC_OFFSET + DST_OFFSET;

  localtime_r(&now, &current_time);

  snprintf(time_string, sizeof(time_string), time_format_string,
           current_time.tm_hour, current_time.tm_min);

  active_label_rect.bounds(menu_positions[active_label_index]);
  menu_labels[0].color(active_label_index == 0 ? uix_color_t::black
                                               : uix_color_t::lime_green);
  menu_labels[1].color(active_label_index == 1 ? uix_color_t::black
                                               : uix_color_t::lime_green);
  menu_labels[2].color(active_label_index == 2 ? uix_color_t::black
                                               : uix_color_t::lime_green);
  menu_labels[3].color(active_label_index == 3 ? uix_color_t::black
                                               : uix_color_t::lime_green);
  time_label.text(time_string);

  while (lcd.dirty()) {
    lcd.update();
  }
}

void app_loop(void* params) {
  while (true) {
    uint32_t started = pdTICKS_TO_MS(xTaskGetTickCount());

    draw_screen();

    uint16_t elapsed = pdTICKS_TO_MS(xTaskGetTickCount()) - started;

    vTaskDelay(pdMS_TO_TICKS(17 - elapsed));
  }
}

void paint_rect(rect_t::control_surface_type& dst, const srect16& clip,
                void* state) {
  draw::filled_rectangle(dst, clip, uix_color_t::lime_green);
}

extern "C" void app_main() {
  panel_lcd_init();

  lcd.buffer_size(LCD_TRANSFER_SIZE);
  lcd.buffer1((uint8_t*)panel_lcd_transfer_buffer());
  lcd.buffer2((uint8_t*)panel_lcd_transfer_buffer2());
  lcd.on_flush_callback(uix_flush);

  small_text_font.initialize();
  large_text_font.initialize();
  clock_text_font.initialize();

  loading_screen.dimensions({LCD_WIDTH, LCD_HEIGHT});
  loading_screen.background_color(scr_color_t::black);

  loading_label.bounds(srect16(0, 0, LCD_WIDTH, LCD_HEIGHT));
  loading_label.font(large_text_font);
  loading_label.color(uix_color_t::lime_green);
  loading_label.text(connecting_format_string);
  loading_label.text_justify(uix_justify::center);
  loading_screen.register_control(loading_label);

  lcd.active_screen(loading_screen);
  lcd.update();

  wifi.connect(WIFI_SSID, WIFI_PSK);
  while (wifi.state() != wifi_manager_state::connected) {
    vTaskDelay(pdMS_TO_TICKS(500));
  }

  esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(NTP_SERVER);
  ESP_ERROR_CHECK(esp_netif_sntp_init(&config));

  loading_label.text(sync_time_format_string);
  while (lcd.dirty()) {
    lcd.update();
  }

  int retry = 0;

  while (sntp_get_sync_status() == SNTP_SYNC_STATUS_RESET && ++retry < 10) {
    vTaskDelay(pdMS_TO_TICKS(500));
  }

  loading_label.text();
  while (lcd.dirty()) {
    lcd.update();
  }

  main_screen.dimensions({LCD_WIDTH, LCD_HEIGHT});
  main_screen.background_color(scr_color_t::black);

  time_label.bounds(srect16(0, 0, LCD_WIDTH - 1, LCD_HEIGHT - 1));
  time_label.font(clock_text_font);
  time_label.color(uix_color_t::lime_green);
  time_label.text_justify(uix_justify::center);
  main_screen.register_control(time_label);

  active_label_rect.on_paint_callback(paint_rect);
  main_screen.register_control(active_label_rect);

  menu_positions[0] = srect16(0, 0, 60, 20);
  menu_positions[1] = srect16(61, 0, 120, 20);
  menu_positions[2] = srect16(121, 0, 180, 20);
  menu_positions[3] = srect16(181, 0, 240, 20);

  menu_labels[0].bounds(menu_positions[0]);
  menu_labels[1].bounds(menu_positions[1]);
  menu_labels[2].bounds(menu_positions[2]);
  menu_labels[3].bounds(menu_positions[3]);
  menu_labels[0].font(large_text_font);
  menu_labels[1].font(large_text_font);
  menu_labels[2].font(large_text_font);
  menu_labels[3].font(large_text_font);
  menu_labels[0].text("DATA");
  menu_labels[1].text("STAT");
  menu_labels[2].text("INV");
  menu_labels[3].text("MISC");
  menu_labels[0].text_justify(uix_justify::center);
  menu_labels[1].text_justify(uix_justify::center);
  menu_labels[2].text_justify(uix_justify::center);
  menu_labels[3].text_justify(uix_justify::center);
  main_screen.register_control(menu_labels[0]);
  main_screen.register_control(menu_labels[1]);
  main_screen.register_control(menu_labels[2]);
  main_screen.register_control(menu_labels[3]);

  lcd.active_screen(main_screen);

  xTaskCreatePinnedToCore(app_loop, "app", 12000, nullptr, 10, nullptr, 0);
}

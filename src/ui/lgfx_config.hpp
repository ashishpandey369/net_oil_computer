#pragma once

#include <LovyanGFX.hpp>
#include "pins.h"

namespace noc {

class LGFX_NOC : public lgfx::LGFX_Device {
    lgfx::Panel_ILI9488  _panel_instance;
    lgfx::Bus_SPI        _bus_instance;
    lgfx::Light_PWM      _light_instance;
    lgfx::Touch_XPT2046  _touch_instance;

public:
    LGFX_NOC() {
        { // SPI Bus configuration (FSPI / SPI2 on ESP32-S3)
            auto cfg = _bus_instance.config();
            cfg.spi_host   = SPI2_HOST;
            cfg.spi_mode   = 0;
            cfg.freq_write = 40000000; // 40 MHz write
            cfg.freq_read  = 16000000;
            cfg.spi_3wire  = false;
            cfg.use_lock   = true;
            cfg.dma_channel = SPI_DMA_CH_AUTO;
            cfg.pin_sclk   = PIN_SPI_SCLK;
            cfg.pin_mosi   = PIN_SPI_MOSI;
            cfg.pin_miso   = PIN_SPI_MISO;
            cfg.pin_dc     = PIN_TFT_DC;
            _bus_instance.config(cfg);
            _panel_instance.setBus(&_bus_instance);
        }

        { // ILI9488 480x320 Panel configuration
            auto cfg = _panel_instance.config();
            cfg.pin_cs           = PIN_TFT_CS;
            cfg.pin_rst          = PIN_TFT_RST;
            cfg.pin_busy         = -1;
            cfg.panel_width      = 320;
            cfg.panel_height     = 480;
            cfg.offset_x         = 0;
            cfg.offset_y         = 0;
            cfg.offset_rotation  = 0;
            cfg.dummy_read_pixel = 8;
            cfg.dummy_read_bits  = 1;
            cfg.readable         = true;
            cfg.invert           = false;
            cfg.rgb_order        = false;
            cfg.dlen_16bit       = false;
            cfg.bus_shared       = true; // Shared with XPT2046 touch controller
            _panel_instance.config(cfg);
        }

        { // PWM Backlight
            auto cfg = _light_instance.config();
            cfg.pin_bl      = PIN_TFT_BL;
            cfg.invert      = false;
            cfg.freq        = 12000;
            cfg.pwm_channel = 7;
            _light_instance.config(cfg);
            _panel_instance.setLight(&_light_instance);
        }

        { // XPT2046 Resistive Touch Controller on shared SPI bus
            auto cfg = _touch_instance.config();
            cfg.x_min      = 300;
            cfg.x_max      = 3850;
            cfg.y_min      = 250;
            cfg.y_max      = 3850;
            cfg.pin_int    = PIN_TOUCH_IRQ;
            cfg.bus_shared = true;
            cfg.offset_rotation = 0;
            cfg.spi_host   = SPI2_HOST;
            cfg.freq       = 2000000;
            cfg.pin_sclk   = PIN_SPI_SCLK;
            cfg.pin_mosi   = PIN_SPI_MOSI;
            cfg.pin_miso   = PIN_SPI_MISO;
            cfg.pin_cs     = PIN_TOUCH_CS;
            _touch_instance.config(cfg);
            _panel_instance.setTouch(&_touch_instance);
        }

        setPanel(&_panel_instance);
    }
};

} // namespace noc

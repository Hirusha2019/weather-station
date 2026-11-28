#ifndef CONFIG_H
#define CONFIG_H

// ==========================================
// PIN DEFINITIONS (Based on Pin Mapping Doc)
// ==========================================
#define I2C_SDA_PIN      21
#define I2C_SCL_PIN      22

// Physical LCD wiring soldered per schematic: SDA=GPIO26, SCL=GPIO14.
#define LCD_I2C_SDA_PIN  26
#define LCD_I2C_SCL_PIN  14

#define SPI_CS_PIN       5
#define SPI_SCK_PIN      18
#define SPI_MISO_PIN     19
#define SPI_MOSI_PIN     23

#define LCD_I2C_ADDRESS  0x27
#define LCD_COLUMNS      16
#define LCD_ROWS         2

// Brief heartbeat indicator; GPIO 13 is unused in the current pin map.
#define STATUS_LED_PIN   13

#define ANEMOMETER_PIN   25
#define HX711_DOUT_PIN   32
#define HX711_SCK_PIN    33
#define SERVO_PIN        16
#define LDR_PIN          34
#define BATTERY_PIN      35
#define UV_PIN           36
#define RAIN_DROP_PIN    27

#define MT6701_I2C_ADDRESS 0x06
#define DS3231_I2C_ADDRESS 0x68

// Dimensions from generate_rain_gauge.py; confirm against the assembled gauge.
#define RAIN_FUNNEL_DIAMETER_MM 100.0f
#define RAIN_CYLINDER_INNER_DIAMETER_MM 46.0f
#define HX711_CALIBRATION_FACTOR 2280.0f

#endif // CONFIG_H

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "nvs_flash.h"
#include "mqtt_client.h"
#include "esp_netif.h"

#define WIFI_SSID      "SSID"
#define WIFI_PASS      "PASS"

#define MQTT_BROKER    "mqtt://broker.hivemq.com:1883"
#define MQTT_TOPIC     "esp32s3/gps"

#define GPS_UART_PORT  UART_NUM_1
#define GPS_TX_PIN     17
#define GPS_RX_PIN     16
#define GPS_BAUD_RATE  9600
#define BUF_SIZE       1024

static const char *TAG = "GPS_MQTT";

static esp_mqtt_client_handle_t mqtt_client;

/* ---------- WiFi ---------- */

static void wifi_init(void)
{
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASS,
        },
    };

    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    esp_wifi_start();
    esp_wifi_connect();

    ESP_LOGI(TAG, "Connecting to WiFi...");
}

/* ---------- MQTT ---------- */

static void mqtt_init(void)
{
    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = MQTT_BROKER,
    };

    mqtt_client = esp_mqtt_client_init(&mqtt_cfg);
    esp_mqtt_client_start(mqtt_client);

    ESP_LOGI(TAG, "MQTT started");
}

/* ---------- GPS ---------- */

double convert_to_decimal(double raw, char direction)
{
    int degrees = (int)(raw / 100);
    double minutes = raw - (degrees * 100);
    double decimal = degrees + (minutes / 60.0);

    if (direction == 'S' || direction == 'W')
        decimal *= -1.0;

    return decimal;
}

void parse_and_publish(char *nmea)
{
    char *token;
    int field = 0;

    double latitude = 0;
    double longitude = 0;
    char lat_dir = 0;
    char lon_dir = 0;
    int fix_quality = 0;
    int satellites = 0;
    double altitude = 0;

    token = strtok(nmea, ",");

    while (token != NULL)
    {
        switch (field)
        {
            case 2: latitude = atof(token); break;
            case 3: lat_dir = token[0]; break;
            case 4: longitude = atof(token); break;
            case 5: lon_dir = token[0]; break;
            case 6: fix_quality = atoi(token); break;
            case 7: satellites = atoi(token); break;
            case 9: altitude = atof(token); break;
        }

        token = strtok(NULL, ",");
        field++;
    }

    double lat_dec = convert_to_decimal(latitude, lat_dir);
    double lon_dec = convert_to_decimal(longitude, lon_dir);

    char payload[256];
    snprintf(payload, sizeof(payload),
             "{\"lat\":%.6f,\"lon\":%.6f,\"sat\":%d,\"alt\":%.2f,\"fix\":%d}",
             lat_dec, lon_dec, satellites, altitude, fix_quality);

    esp_mqtt_client_publish(mqtt_client, MQTT_TOPIC, payload, 0, 1, 0);

    ESP_LOGI(TAG, "Published: %s", payload);
}

/* ---------- MAIN ---------- */

void app_main(void)
{
    nvs_flash_init();
    wifi_init();
    mqtt_init();

    uart_config_t uart_config = {
        .baud_rate = GPS_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_APB,
    };

    uart_driver_install(GPS_UART_PORT, BUF_SIZE * 2, 0, 0, NULL, 0);
    uart_param_config(GPS_UART_PORT, &uart_config);
    uart_set_pin(GPS_UART_PORT, GPS_TX_PIN, GPS_RX_PIN,
                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);

    uint8_t *data = malloc(BUF_SIZE);

    ESP_LOGI(TAG, "System started");

    while (1)
    {
        int len = uart_read_bytes(GPS_UART_PORT, data, BUF_SIZE - 1, pdMS_TO_TICKS(1000));

        if (len > 0)
        {
            data[len] = '\0';

            char *gga_ptr = strstr((char *)data, "$GNGGA");
            if (!gga_ptr)
                gga_ptr = strstr((char *)data, "$GPGGA");

            if (gga_ptr)
            {
                char line[200];
                sscanf(gga_ptr, "%[^\n]", line);
                parse_and_publish(line);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
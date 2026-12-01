
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_err.h"
#include "esp_adc/adc_oneshot.h"

#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_http_server.h"

#include "nvs_flash.h"

// ==========================================
// WIFI CONFIGURATION
// ==========================================

#define WIFI_SSID       "Gaisano Mall"
#define WIFI_PASSWORD   "012345678"

// ==========================================
// MQ-2 ADC CONFIGURATION
// ==========================================

#define MQ2_ADC_UNIT       ADC_UNIT_1
#define MQ2_ADC_CHANNEL    ADC_CHANNEL_6
#define MQ2_ADC_ATTEN      ADC_ATTEN_DB_12

static const char *TAG = "MQ2_SENSOR";

// ==========================================
// GLOBAL VARIABLES
// ==========================================

static adc_oneshot_unit_handle_t adc_handle;
static httpd_handle_t server = NULL;

// Embedded HTML file
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[] asm("_binary_index_html_end");

// ==========================================
// READ MQ-2 SENSOR
// ==========================================

static int read_mq2_sensor(void)
{
    int adc_raw = 0;

    esp_err_t result = adc_oneshot_read(
        adc_handle,
        MQ2_ADC_CHANNEL,
        &adc_raw
    );

    if (result != ESP_OK) {
        ESP_LOGE(TAG, "ADC reading failed: %s",
                 esp_err_to_name(result));
        return -1;
    }

    return adc_raw;
}

// ==========================================
// ROOT HTTP HANDLER
// SERVES THE HTML DASHBOARD
// ==========================================

static esp_err_t root_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");

    return httpd_resp_send(
        req,
        (const char *)index_html_start,
        index_html_end - index_html_start
    );
}

// ==========================================
// SENSOR HTTP HANDLER
// RETURNS ADC DATA AS JSON
// ==========================================

static esp_err_t sensor_handler(httpd_req_t *req)
{
    int adc_value = read_mq2_sensor();

    if (adc_value < 0) {
        httpd_resp_send_err(
            req,
            HTTPD_500_INTERNAL_SERVER_ERROR,
            "Sensor reading failed"
        );

        return ESP_FAIL;
    }

    char response[64];

    snprintf(
        response,
        sizeof(response),
        "{\"adc\":%d}",
        adc_value
    );

    httpd_resp_set_type(req, "application/json");

    return httpd_resp_send(
        req,
        response,
        HTTPD_RESP_USE_STRLEN
    );
}

// ==========================================
// START HTTP WEB SERVER
// ==========================================

static void start_webserver(void)
{
    if (server != NULL) {
        return;
    }

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();

    esp_err_t result = httpd_start(&server, &config);

    if (result == ESP_OK) {

        // Root dashboard endpoint
        httpd_uri_t root_uri = {
            .uri = "/",
            .method = HTTP_GET,
            .handler = root_handler,
            .user_ctx = NULL
        };

        // Sensor data endpoint
        httpd_uri_t sensor_uri = {
            .uri = "/sensor",
            .method = HTTP_GET,
            .handler = sensor_handler,
            .user_ctx = NULL
        };

        ESP_ERROR_CHECK(
            httpd_register_uri_handler(server, &root_uri)
        );

        ESP_ERROR_CHECK(
            httpd_register_uri_handler(server, &sensor_uri)
        );

        ESP_LOGI(TAG, "HTTP server started successfully");
        ESP_LOGI(TAG, "Open the ESP32 IP address in your browser");
    }
    else {
        ESP_LOGE(TAG, "Failed to start HTTP server: %s",
                 esp_err_to_name(result));
    }
}

// ==========================================
// WIFI EVENT HANDLER
// ==========================================

static void wifi_event_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data
)
{
    // Wi-Fi started
    if (event_base == WIFI_EVENT &&
        event_id == WIFI_EVENT_STA_START) {

        ESP_LOGI(TAG, "Wi-Fi started. Connecting...");
        esp_wifi_connect();
    }

    // Wi-Fi disconnected
    else if (event_base == WIFI_EVENT &&
             event_id == WIFI_EVENT_STA_DISCONNECTED) {

        ESP_LOGW(TAG, "Wi-Fi disconnected. Reconnecting...");
        esp_wifi_connect();
    }

    // Successfully received IP address
    else if (event_base == IP_EVENT &&
             event_id == IP_EVENT_STA_GOT_IP) {

        ip_event_got_ip_t *event =
            (ip_event_got_ip_t *)event_data;

        ESP_LOGI(
            TAG,
            "Connected to Wi-Fi!"
        );

        ESP_LOGI(
            TAG,
            "ESP32 IP Address: " IPSTR,
            IP2STR(&event->ip_info.ip)
        );

        start_webserver();
    }
}

// ==========================================
// INITIALIZE WIFI STATION MODE
// ==========================================

static void wifi_init_sta(void)
{
    // Initialize network interface
    ESP_ERROR_CHECK(esp_netif_init());

    // Create default event loop
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    // Create Wi-Fi station interface
    esp_netif_create_default_wifi_sta();

    // Initialize Wi-Fi driver
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();

    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    // Register Wi-Fi event handler
    ESP_ERROR_CHECK(
        esp_event_handler_register(
            WIFI_EVENT,
            ESP_EVENT_ANY_ID,
            &wifi_event_handler,
            NULL
        )
    );

    // Register IP event handler
    ESP_ERROR_CHECK(
        esp_event_handler_register(
            IP_EVENT,
            IP_EVENT_STA_GOT_IP,
            &wifi_event_handler,
            NULL
        )
    );

    // Configure Wi-Fi credentials
    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASSWORD
        }
    };

    // Set Wi-Fi station mode
    ESP_ERROR_CHECK(
        esp_wifi_set_mode(WIFI_MODE_STA)
    );

    // Apply Wi-Fi configuration
    ESP_ERROR_CHECK(
        esp_wifi_set_config(
            WIFI_IF_STA,
            &wifi_config
        )
    );

    // Start Wi-Fi
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "Connecting to Wi-Fi network...");
}

// ==========================================
// INITIALIZE MQ-2 ADC
// ==========================================

static void mq2_init(void)
{
    // ADC unit configuration
    adc_oneshot_unit_init_cfg_t init_config = {
        .unit_id = MQ2_ADC_UNIT
    };

    ESP_ERROR_CHECK(
        adc_oneshot_new_unit(
            &init_config,
            &adc_handle
        )
    );

    // ADC channel configuration
    adc_oneshot_chan_cfg_t channel_config = {
        .bitwidth = ADC_BITWIDTH_12,
        .atten = MQ2_ADC_ATTEN
    };

    ESP_ERROR_CHECK(
        adc_oneshot_config_channel(
            adc_handle,
            MQ2_ADC_CHANNEL,
            &channel_config
        )
    );

    ESP_LOGI(TAG, "MQ-2 ADC initialized on GPIO34");
}

// ==========================================
// MAIN APPLICATION
// ==========================================

void app_main(void)
{
    ESP_LOGI(TAG, "Starting MQ-2 Gas Monitoring System");

    // Initialize NVS
    esp_err_t ret = nvs_flash_init();

    if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
        ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {

        ESP_ERROR_CHECK(nvs_flash_erase());

        ret = nvs_flash_init();
    }

    ESP_ERROR_CHECK(ret);

    // Initialize MQ-2 sensor
    mq2_init();

    // Initialize Wi-Fi
    wifi_init_sta();

    ESP_LOGI(TAG, "System initialization complete");
}

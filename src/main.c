#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"

#include "secrets.h"

/* GPIO CONFIGURATION */

#define LED_LOW_GPIO        GPIO_NUM_18
#define LED_NORMAL_GPIO     GPIO_NUM_19
#define LED_HIGH_GPIO       GPIO_NUM_23

/* Speed indicator LEDs (active HIGH, through a series resistor to GND) */

#define IND_LOW_GPIO        GPIO_NUM_21
#define IND_NORMAL_GPIO     GPIO_NUM_22
#define IND_HIGH_GPIO       GPIO_NUM_32

#define BUTTON_OFF_GPIO     GPIO_NUM_25
#define BUTTON_LOW_GPIO     GPIO_NUM_26
#define BUTTON_NORMAL_GPIO  GPIO_NUM_27
#define BUTTON_HIGH_GPIO    GPIO_NUM_33

#define WIFI_CONNECTED_BIT BIT0

#define HTTP_RESPONSE_MAX  4096
#define ID_TOKEN_MAX       1536
#define REFRESH_TOKEN_MAX  1024
#define FIREBASE_URL_MAX   1800

#define POLL_INTERVAL_MS   2000
#define SIGN_IN_RETRY_MS   10000
#define REFRESH_MARGIN_S   300

#define BUTTON_DEBOUNCE_MS 30
#define BUTTON_SCAN_MS     20

#define BUTTON_QUEUE_LENGTH 1

/* RELAY POLARITY
   The relay module is active LOW:
   GPIO LOW  = relay ON
   GPIO HIGH = relay OFF */

#define RELAY_ON_LEVEL         0
#define RELAY_OFF_LEVEL        1

/* Pause between releasing one speed relay and energizing the next.
   Adjust to the relay and motor specifications. */
#define RELAY_SWITCH_DELAY_MS  100

/* Marks the relay state as unknown, so the first call always applies. */
#define POWER_LEVEL_UNKNOWN    0xFF

static const char *TAG = "SMART_FAN";

static EventGroupHandle_t wifi_event_group;
static QueueHandle_t button_queue;

/* Both tasks change the LEDs, so they take turns. */
static SemaphoreHandle_t led_mutex;

/* FIREBASE VARIABLES */

static char http_response[HTTP_RESPONSE_MAX];
static int http_response_len = 0;

static char firebase_id_token[ID_TOKEN_MAX];
static char firebase_refresh_token[REFRESH_TOKEN_MAX];

static int firebase_token_lifetime_s = 0;
static TickType_t firebase_token_obtained_tick = 0;

static int last_db_http_status = 0;

static char firebase_url[FIREBASE_URL_MAX];

/* Power level currently applied to the relays (protected by led_mutex). */
static uint8_t applied_power_level = POWER_LEVEL_UNKNOWN;

/* LED INITIALIZATION */

static esp_err_t initialize_leds(void)
{
    gpio_config_t io_config = {
        .pin_bit_mask = (1ULL << LED_LOW_GPIO) |
                        (1ULL << LED_NORMAL_GPIO) |
                        (1ULL << LED_HIGH_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };

    /* Latch the OFF level (HIGH) before the pins become outputs, so the
       active LOW relays are not briefly energized at start-up. */

    gpio_set_level(LED_LOW_GPIO, RELAY_OFF_LEVEL);
    gpio_set_level(LED_NORMAL_GPIO, RELAY_OFF_LEVEL);
    gpio_set_level(LED_HIGH_GPIO, RELAY_OFF_LEVEL);

    esp_err_t err = gpio_config(&io_config);

    if (err != ESP_OK) {
        return err;
    }

    /* Drive OFF again now that the pins are outputs. */

    gpio_set_level(LED_LOW_GPIO, RELAY_OFF_LEVEL);
    gpio_set_level(LED_NORMAL_GPIO, RELAY_OFF_LEVEL);
    gpio_set_level(LED_HIGH_GPIO, RELAY_OFF_LEVEL);

    /* Speed indicator LEDs: plain outputs, start OFF (LOW). */

    gpio_config_t ind_config = {
        .pin_bit_mask = (1ULL << IND_LOW_GPIO) |
                        (1ULL << IND_NORMAL_GPIO) |
                        (1ULL << IND_HIGH_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };

    err = gpio_config(&ind_config);

    if (err != ESP_OK) {
        return err;
    }

    gpio_set_level(IND_LOW_GPIO, 0);
    gpio_set_level(IND_NORMAL_GPIO, 0);
    gpio_set_level(IND_HIGH_GPIO, 0);

    return ESP_OK;
}

/* BUTTON INITIALIZATION */

static esp_err_t initialize_buttons(void)
{
    gpio_config_t io_config = {
        .pin_bit_mask = (1ULL << BUTTON_OFF_GPIO) |
                        (1ULL << BUTTON_LOW_GPIO) |
                        (1ULL << BUTTON_NORMAL_GPIO) |
                        (1ULL << BUTTON_HIGH_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };

    return gpio_config(&io_config);
}

/* FAN POWER CONTROL */

/* Turn every speed relay OFF. Caller must hold led_mutex. */

static void relays_all_off(void)
{
    ESP_ERROR_CHECK(gpio_set_level(LED_LOW_GPIO, RELAY_OFF_LEVEL));
    ESP_ERROR_CHECK(gpio_set_level(LED_NORMAL_GPIO, RELAY_OFF_LEVEL));
    ESP_ERROR_CHECK(gpio_set_level(LED_HIGH_GPIO, RELAY_OFF_LEVEL));
}

static void set_fan_power_level(uint8_t power_level)
{
    gpio_num_t target_gpio;

    switch (power_level) {
        case 0:
            target_gpio = GPIO_NUM_NC;      /* all relays OFF */
            break;

        case 33:
            target_gpio = LED_LOW_GPIO;
            break;

        case 66:
            target_gpio = LED_NORMAL_GPIO;
            break;

        case 100:
            target_gpio = LED_HIGH_GPIO;
            break;

        default:
            ESP_LOGW(TAG, "Invalid fan power level: %u",
                     (unsigned int)power_level);
            return;
    }

    xSemaphoreTake(led_mutex, portMAX_DELAY);

    /* Avoid unnecessary relay switching. */

    if (power_level == applied_power_level) {
        xSemaphoreGive(led_mutex);
        return;
    }

    bool was_running =
        applied_power_level != 0 &&
        applied_power_level != POWER_LEVEL_UNKNOWN;

    /* Break before make: release every speed relay first, so two
       speed windings are never energized at the same time. */

    relays_all_off();

    if (target_gpio != GPIO_NUM_NC) {

        if (was_running) {
            /* Give the previous relay contact time to open. */
            vTaskDelay(pdMS_TO_TICKS(RELAY_SWITCH_DELAY_MS));
        }

        ESP_ERROR_CHECK(gpio_set_level(target_gpio, RELAY_ON_LEVEL));
    }

    /* Speed indicator LEDs follow the relays (active HIGH). */

    ESP_ERROR_CHECK(gpio_set_level(IND_LOW_GPIO,
                                   target_gpio == LED_LOW_GPIO));
    ESP_ERROR_CHECK(gpio_set_level(IND_NORMAL_GPIO,
                                   target_gpio == LED_NORMAL_GPIO));
    ESP_ERROR_CHECK(gpio_set_level(IND_HIGH_GPIO,
                                   target_gpio == LED_HIGH_GPIO));

    applied_power_level = power_level;

    xSemaphoreGive(led_mutex);

    /* Logged levels are the values written (0 = relay ON). */

    ESP_LOGI(TAG, "Fan power level: %u%% (GPIO18=%d GPIO19=%d GPIO23=%d)",
             (unsigned int)power_level,
             target_gpio == LED_LOW_GPIO ? RELAY_ON_LEVEL : RELAY_OFF_LEVEL,
             target_gpio == LED_NORMAL_GPIO ? RELAY_ON_LEVEL : RELAY_OFF_LEVEL,
             target_gpio == LED_HIGH_GPIO ? RELAY_ON_LEVEL : RELAY_OFF_LEVEL);
}

/* WIFI EVENT HANDLER */

static void wifi_event_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data)
{
    if (event_base == WIFI_EVENT &&
        event_id == WIFI_EVENT_STA_START) {

        ESP_LOGI(TAG, "Connecting to Wi-Fi...");
        ESP_ERROR_CHECK(esp_wifi_connect());
    }
    else if (event_base == WIFI_EVENT &&
             event_id == WIFI_EVENT_STA_DISCONNECTED) {

        xEventGroupClearBits(wifi_event_group, WIFI_CONNECTED_BIT);

        ESP_LOGW(TAG, "Wi-Fi disconnected. Reconnecting...");

        /* Do not reboot the board if a reconnect attempt is refused;
           the next disconnect event will try again. */
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_connect());
    }
    else if (event_base == IP_EVENT &&
             event_id == IP_EVENT_STA_GOT_IP) {

        ip_event_got_ip_t *event =
            (ip_event_got_ip_t *)event_data;

        ESP_LOGI(TAG, "Wi-Fi connected!");
        ESP_LOGI(TAG, "IP Address: " IPSTR,
                 IP2STR(&event->ip_info.ip));

        xEventGroupSetBits(wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

/* WIFI INITIALIZATION */

static void initialize_wifi(void)
{
    wifi_event_group = xEventGroupCreate();

    ESP_ERROR_CHECK(
        wifi_event_group != NULL ? ESP_OK : ESP_ERR_NO_MEM
    );

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    esp_netif_create_default_wifi_sta();

    wifi_init_config_t wifi_init_config =
        WIFI_INIT_CONFIG_DEFAULT();

    ESP_ERROR_CHECK(esp_wifi_init(&wifi_init_config));

    ESP_ERROR_CHECK(esp_event_handler_register(
        WIFI_EVENT,
        ESP_EVENT_ANY_ID,
        &wifi_event_handler,
        NULL
    ));

    ESP_ERROR_CHECK(esp_event_handler_register(
        IP_EVENT,
        IP_EVENT_STA_GOT_IP,
        &wifi_event_handler,
        NULL
    ));

    wifi_config_t wifi_config = {0};

    strncpy(
        (char *)wifi_config.sta.ssid,
        WIFI_SSID,
        sizeof(wifi_config.sta.ssid) - 1
    );

    strncpy(
        (char *)wifi_config.sta.password,
        WIFI_PASSWORD,
        sizeof(wifi_config.sta.password) - 1
    );

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    ESP_ERROR_CHECK(esp_wifi_set_config(
        WIFI_IF_STA,
        &wifi_config
    ));

    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));

    ESP_LOGI(TAG, "Wi-Fi station initialized.");
}

/* HTTP RESPONSE HANDLER */

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_DATA) {

        if (http_response_len + evt->data_len <
            HTTP_RESPONSE_MAX - 1) {

            memcpy(
                http_response + http_response_len,
                evt->data,
                evt->data_len
            );

            http_response_len += evt->data_len;

            http_response[http_response_len] = '\0';
        }
        else {
            ESP_LOGW(TAG, "HTTP response too large");
        }
    }

    return ESP_OK;
}

/* FIREBASE SIGN-IN */

static esp_err_t firebase_sign_in(void)
{
    esp_err_t result = ESP_FAIL;

    http_response_len = 0;
    http_response[0] = '\0';

    cJSON *body = cJSON_CreateObject();

    if (body == NULL) {
        return ESP_ERR_NO_MEM;
    }

    cJSON_AddStringToObject(
        body, "email", FIREBASE_USER_EMAIL
    );

    cJSON_AddStringToObject(
        body, "password", FIREBASE_USER_PASSWORD
    );

    cJSON_AddBoolToObject(
        body, "returnSecureToken", true
    );

    char *body_text = cJSON_PrintUnformatted(body);

    cJSON_Delete(body);

    if (body_text == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_http_client_config_t config = {
        .url = "https://identitytoolkit.googleapis.com/v1/accounts:signInWithPassword?key=" FIREBASE_API_KEY,
        .method = HTTP_METHOD_POST,
        .event_handler = http_event_handler,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 10000,
    };

    esp_http_client_handle_t client =
        esp_http_client_init(&config);

    if (client == NULL) {
        free(body_text);
        return ESP_FAIL;
    }

    esp_http_client_set_header(
        client, "Content-Type", "application/json"
    );

    esp_http_client_set_post_field(
        client, body_text, strlen(body_text)
    );

    esp_err_t err = esp_http_client_perform(client);

    if (err != ESP_OK) {

        ESP_LOGE(TAG, "HTTPS request failed: %s",
                 esp_err_to_name(err));
    }
    else {

        int status = esp_http_client_get_status_code(client);

        if (status != 200) {

            ESP_LOGE(TAG, "Firebase sign-in HTTP status: %d",
                     status);

            ESP_LOGE(TAG, "Firebase reply: %s",
                     http_response);
        }
        else {

            cJSON *root = cJSON_Parse(http_response);

            if (root == NULL) {

                ESP_LOGE(TAG, "Could not parse Firebase reply.");
            }
            else {

                cJSON *id =
                    cJSON_GetObjectItem(root, "idToken");

                cJSON *refresh =
                    cJSON_GetObjectItem(root, "refreshToken");

                cJSON *expires =
                    cJSON_GetObjectItem(root, "expiresIn");

                if (cJSON_IsString(id) &&
                    cJSON_IsString(refresh) &&
                    cJSON_IsString(expires) &&
                    strlen(id->valuestring) < ID_TOKEN_MAX &&
                    strlen(refresh->valuestring) < REFRESH_TOKEN_MAX) {

                    snprintf(
                        firebase_id_token,
                        sizeof(firebase_id_token),
                        "%s",
                        id->valuestring
                    );

                    snprintf(
                        firebase_refresh_token,
                        sizeof(firebase_refresh_token),
                        "%s",
                        refresh->valuestring
                    );

                    firebase_token_lifetime_s =
                        atoi(expires->valuestring);

                    firebase_token_obtained_tick =
                        xTaskGetTickCount();

                    result = ESP_OK;
                }
                else {
                    ESP_LOGE(TAG,
                             "Firebase reply is missing expected fields.");
                }

                cJSON_Delete(root);
            }
        }
    }

    esp_http_client_cleanup(client);
    free(body_text);

    return result;
}

/* FIREBASE TOKEN REFRESH */

static esp_err_t firebase_refresh_session(void)
{
    esp_err_t result = ESP_FAIL;

    http_response_len = 0;
    http_response[0] = '\0';

    char body[REFRESH_TOKEN_MAX + 64];

    int n = snprintf(
        body,
        sizeof(body),
        "grant_type=refresh_token&refresh_token=%s",
        firebase_refresh_token
    );

    if (n < 0 || n >= (int)sizeof(body)) {
        return ESP_ERR_INVALID_SIZE;
    }

    esp_http_client_config_t config = {
        .url = "https://securetoken.googleapis.com/v1/token?key=" FIREBASE_API_KEY,
        .method = HTTP_METHOD_POST,
        .event_handler = http_event_handler,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 10000,
    };

    esp_http_client_handle_t client =
        esp_http_client_init(&config);

    if (client == NULL) {
        return ESP_FAIL;
    }

    esp_http_client_set_header(
        client,
        "Content-Type",
        "application/x-www-form-urlencoded"
    );

    esp_http_client_set_post_field(
        client, body, strlen(body)
    );

    esp_err_t err = esp_http_client_perform(client);

    if (err != ESP_OK) {

        ESP_LOGE(TAG, "Token refresh request failed: %s",
                 esp_err_to_name(err));
    }
    else {

        int status = esp_http_client_get_status_code(client);

        if (status != 200) {

            ESP_LOGE(TAG, "Token refresh HTTP status: %d",
                     status);
        }
        else {

            cJSON *root = cJSON_Parse(http_response);

            if (root == NULL) {

                ESP_LOGE(TAG, "Could not parse token refresh reply.");
            }
            else {

                cJSON *id =
                    cJSON_GetObjectItem(root, "id_token");

                cJSON *refresh =
                    cJSON_GetObjectItem(root, "refresh_token");

                cJSON *expires =
                    cJSON_GetObjectItem(root, "expires_in");

                if (cJSON_IsString(id) &&
                    cJSON_IsString(refresh) &&
                    cJSON_IsString(expires) &&
                    strlen(id->valuestring) < ID_TOKEN_MAX &&
                    strlen(refresh->valuestring) < REFRESH_TOKEN_MAX) {

                    snprintf(
                        firebase_id_token,
                        sizeof(firebase_id_token),
                        "%s",
                        id->valuestring
                    );

                    snprintf(
                        firebase_refresh_token,
                        sizeof(firebase_refresh_token),
                        "%s",
                        refresh->valuestring
                    );

                    firebase_token_lifetime_s =
                        atoi(expires->valuestring);

                    firebase_token_obtained_tick =
                        xTaskGetTickCount();

                    result = ESP_OK;
                }
                else {
                    ESP_LOGE(TAG,
                             "Token refresh reply is missing expected fields.");
                }

                cJSON_Delete(root);
            }
        }
    }

    esp_http_client_cleanup(client);

    return result;
}

/* TOKEN EXPIRATION CHECK */

static bool token_needs_refresh(void)
{
    uint32_t age_s =
        ((uint32_t)(
            xTaskGetTickCount() -
            firebase_token_obtained_tick
        ) * portTICK_PERIOD_MS) / 1000;

    return (int)age_s >=
           (firebase_token_lifetime_s - REFRESH_MARGIN_S);
}

/* FIREBASE READ */

static esp_err_t firebase_read_power_level(int *level_out)
{
    esp_err_t result = ESP_FAIL;

    http_response_len = 0;
    http_response[0] = '\0';
    last_db_http_status = 0;

    size_t base_len = strlen(FIREBASE_DATABASE_URL);

    while (base_len > 0 &&
           FIREBASE_DATABASE_URL[base_len - 1] == '/') {
        base_len--;
    }

    int n = snprintf(
        firebase_url,
        sizeof(firebase_url),
        "%.*s/fan/powerlevel.json?auth=%s",
        (int)base_len,
        FIREBASE_DATABASE_URL,
        firebase_id_token
    );

    if (n < 0 || n >= (int)sizeof(firebase_url)) {
        ESP_LOGE(TAG, "Database URL is too long.");
        return ESP_ERR_INVALID_SIZE;
    }

    esp_http_client_config_t config = {
        .url = firebase_url,
        .buffer_size = 2048,
        .buffer_size_tx = 2048,
        .method = HTTP_METHOD_GET,
        .event_handler = http_event_handler,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 10000,
    };

    esp_http_client_handle_t client =
        esp_http_client_init(&config);

    if (client == NULL) {
        return ESP_FAIL;
    }

    esp_err_t err = esp_http_client_perform(client);

    if (err != ESP_OK) {

        ESP_LOGE(TAG, "Database request failed: %s",
                 esp_err_to_name(err));
    }
    else {

        int status = esp_http_client_get_status_code(client);

        last_db_http_status = status;

        if (status != 200) {

            ESP_LOGE(TAG, "Database HTTP status: %d",
                     status);

            ESP_LOGE(TAG, "Database reply: %s",
                     http_response);
        }
        else {

            char *end = NULL;

            long value = strtol(
                http_response,
                &end,
                10
            );

            if (end == http_response) {

                ESP_LOGW(TAG,
                         "Database value is not a number: %s",
                         http_response);
            }
            else {

                *level_out = (int)value;
                result = ESP_OK;
            }
        }
    }

    esp_http_client_cleanup(client);

    return result;
}

/* FIREBASE WRITE */

static esp_err_t firebase_write_power_level(uint8_t power_level)
{
    http_response_len = 0;
    http_response[0] = '\0';
    last_db_http_status = 0;

    size_t base_len = strlen(FIREBASE_DATABASE_URL);

    while (base_len > 0 &&
           FIREBASE_DATABASE_URL[base_len - 1] == '/') {
        base_len--;
    }

    int n = snprintf(
        firebase_url,
        sizeof(firebase_url),
        "%.*s/fan/powerlevel.json?auth=%s",
        (int)base_len,
        FIREBASE_DATABASE_URL,
        firebase_id_token
    );

    if (n < 0 || n >= (int)sizeof(firebase_url)) {
        ESP_LOGE(TAG, "Database URL is too long.");
        return ESP_ERR_INVALID_SIZE;
    }

    char body[8];

    snprintf(
        body,
        sizeof(body),
        "%u",
        (unsigned int)power_level
    );

    esp_http_client_config_t config = {
        .url = firebase_url,
        .buffer_size = 2048,
        .buffer_size_tx = 2048,
        .method = HTTP_METHOD_PUT,
        .event_handler = http_event_handler,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 10000,
    };

    esp_http_client_handle_t client =
        esp_http_client_init(&config);

    if (client == NULL) {
        return ESP_FAIL;
    }

    esp_http_client_set_header(
        client,
        "Content-Type",
        "application/json"
    );

    esp_http_client_set_post_field(
        client,
        body,
        strlen(body)
    );

    esp_err_t err = esp_http_client_perform(client);

    if (err != ESP_OK) {

        ESP_LOGE(TAG, "Firebase write failed: %s",
                 esp_err_to_name(err));
    }
    else {

        int status = esp_http_client_get_status_code(client);

        last_db_http_status = status;

        if (status == 200) {

            ESP_LOGI(TAG,
                     "Firebase updated: fan power level %u%%",
                     (unsigned int)power_level);

            err = ESP_OK;
        }
        else {

            ESP_LOGE(TAG, "Firebase write HTTP status: %d",
                     status);

            ESP_LOGE(TAG, "Firebase reply: %s",
                     http_response);

            err = ESP_FAIL;
        }
    }

    esp_http_client_cleanup(client);

    return err;
}

/* PHYSICAL BUTTON TASK */

static void button_task(void *pvParameters)
{
    const gpio_num_t button_pins[] = {
        BUTTON_OFF_GPIO,
        BUTTON_LOW_GPIO,
        BUTTON_NORMAL_GPIO,
        BUTTON_HIGH_GPIO
    };

    const uint8_t power_levels[] = {
        0,
        33,
        66,
        100
    };

    const char *button_names[] = {
        "OFF",
        "LOW",
        "NORMAL",
        "HIGH"
    };

    const size_t button_count =
        sizeof(button_pins) / sizeof(button_pins[0]);

    /* Wiring check at start-up: every button should read 1 (released).
       A 0 here means that GPIO is shorted to GND or the button is
       wired across the wrong pair of legs (always closed). */

    ESP_LOGI(TAG,
             "Physical button task started. "
             "Released levels (expect 1): OFF=%d LOW=%d NORMAL=%d HIGH=%d",
             gpio_get_level(BUTTON_OFF_GPIO),
             gpio_get_level(BUTTON_LOW_GPIO),
             gpio_get_level(BUTTON_NORMAL_GPIO),
             gpio_get_level(BUTTON_HIGH_GPIO));

    while (true) {

        for (size_t i = 0; i < button_count; i++) {

            /* Buttons use internal pull-ups.
               LOW means the button is pressed. */

            if (gpio_get_level(button_pins[i]) == 0) {

                vTaskDelay(
                    pdMS_TO_TICKS(BUTTON_DEBOUNCE_MS)
                );

                /* Confirm that the button is still pressed. */

                if (gpio_get_level(button_pins[i]) == 0) {

                    uint8_t selected_level = power_levels[i];

                    ESP_LOGI(
                        TAG,
                        "Button %s pressed (GPIO %d = 0). Selected level: %u%%",
                        button_names[i],
                        (int)button_pins[i],
                        (unsigned int)selected_level
                    );

                    /* Update LEDs immediately. */

                    set_fan_power_level(selected_level);

                    /* Keep only the latest button selection.
                       The Firebase task processes the queue. */

                    if (xQueueOverwrite(
                            button_queue,
                            &selected_level
                        ) != pdPASS) {

                        ESP_LOGE(TAG,
                                 "Could not queue button selection.");
                    }

                    /* Wait until the button is released. */

                    while (gpio_get_level(button_pins[i]) == 0) {
                        vTaskDelay(
                            pdMS_TO_TICKS(BUTTON_SCAN_MS)
                        );
                    }

                    ESP_LOGI(
                        TAG,
                        "Button %s released (GPIO %d = 1).",
                        button_names[i],
                        (int)button_pins[i]
                    );

                    /* Release debounce. */

                    vTaskDelay(
                        pdMS_TO_TICKS(BUTTON_DEBOUNCE_MS)
                    );
                }
            }
        }

        vTaskDelay(
            pdMS_TO_TICKS(BUTTON_SCAN_MS)
        );
    }
}

/* FIREBASE TASK */

static void firebase_task(void *pvParameters)
{
    xEventGroupWaitBits(
        wifi_event_group,
        WIFI_CONNECTED_BIT,
        pdFALSE,
        pdTRUE,
        portMAX_DELAY
    );

    /* Initial Firebase sign-in. */

    while (true) {

        ESP_LOGI(TAG, "Signing in to Firebase...");

        if (firebase_sign_in() == ESP_OK) {

            ESP_LOGI(
                TAG,
                "Firebase sign-in OK. Token valid for %d seconds.",
                firebase_token_lifetime_s
            );

            break;
        }

        ESP_LOGE(
            TAG,
            "Firebase sign-in failed. Retrying in %d seconds.",
            SIGN_IN_RETRY_MS / 1000
        );

        vTaskDelay(
            pdMS_TO_TICKS(SIGN_IN_RETRY_MS)
        );
    }

    int last_level = -1;

    while (true) {

        xEventGroupWaitBits(
            wifi_event_group,
            WIFI_CONNECTED_BIT,
            pdFALSE,
            pdTRUE,
            portMAX_DELAY
        );

        /* Refresh authentication token when necessary. */

        if (token_needs_refresh()) {

            ESP_LOGI(TAG, "Refreshing Firebase token...");

            if (firebase_refresh_session() == ESP_OK) {

                ESP_LOGI(
                    TAG,
                    "Token refreshed. Valid for %d seconds.",
                    firebase_token_lifetime_s
                );
            }
            else {

                ESP_LOGW(
                    TAG,
                    "Token refresh failed. Signing in again..."
                );

                if (firebase_sign_in() == ESP_OK) {

                    ESP_LOGI(TAG, "Signed in again.");
                }
                else {

                    ESP_LOGE(TAG, "Sign-in failed. Will retry.");

                    vTaskDelay(
                        pdMS_TO_TICKS(SIGN_IN_RETRY_MS)
                    );

                    continue;
                }
            }
        }

        /* Process physical button selections first. */

        uint8_t requested_level;

        if (xQueueReceive(
                button_queue,
                &requested_level,
                0
            ) == pdPASS) {

            ESP_LOGI(
                TAG,
                "Sending physical button selection to Firebase: %u%%",
                (unsigned int)requested_level
            );

            if (firebase_write_power_level(requested_level) == ESP_OK) {

                last_level = requested_level;
            }
            else {

                if (last_db_http_status == 401) {

                    ESP_LOGW(
                        TAG,
                        "Firebase rejected the token. Signing in again..."
                    );

                    if (firebase_sign_in() != ESP_OK) {

                        ESP_LOGE(TAG, "Sign-in failed after write rejection.");
                    }
                }

                bool can_retry =
                    last_db_http_status == 0 ||      /* network error */
                    last_db_http_status == 401 ||    /* token expired */
                    last_db_http_status >= 500;      /* server error  */

                if (can_retry) {

                    /* Put the selection back so it is sent on the next
                       pass. If a newer button press is already waiting,
                       the queue is full and the newer press wins. */

                    xQueueSend(button_queue, &requested_level, 0);

                    ESP_LOGW(TAG, "Button selection not saved. Will retry.");

                    /* Skip this pass's read: Firebase still holds the old
                       value, and reading it would undo the button's LEDs. */

                    vTaskDelay(pdMS_TO_TICKS(POLL_INTERVAL_MS));

                    continue;
                }

                /* Firebase refused the value itself (for example HTTP 403
                   from the database rules). Show what the database holds. */

                ESP_LOGE(TAG,
                         "Firebase refused the button selection. "
                         "Restoring the database value.");

                last_level = -1;
            }
        }

        /* Read the latest value from Firebase.
           This also synchronizes changes from the web app. */

        int level = 0;

        if (firebase_read_power_level(&level) == ESP_OK) {

            /* A button pressed during the read is newer than the value
               just read, so leave the LEDs alone until it is saved. */

            if (uxQueueMessagesWaiting(button_queue) > 0) {

                ESP_LOGD(TAG, "Button pressed during read; value ignored.");
            }
            else if (level != last_level) {

                if (level == 0 ||
                    level == 33 ||
                    level == 66 ||
                    level == 100) {

                    set_fan_power_level((uint8_t)level);
                }
                else {

                    ESP_LOGW(
                        TAG,
                        "Ignoring invalid value from Firebase: %d",
                        level
                    );
                }

                last_level = level;
            }
        }
        else if (last_db_http_status == 401) {

            ESP_LOGW(
                TAG,
                "Database rejected the token. Signing in again..."
            );

            if (firebase_sign_in() != ESP_OK) {

                ESP_LOGE(TAG, "Sign-in failed. Will retry.");

                vTaskDelay(
                    pdMS_TO_TICKS(SIGN_IN_RETRY_MS)
                );

                continue;
            }
        }

        /* Wait for the next poll, but wake up at once if a button
           is pressed, so its selection reaches Firebase quickly. */

        uint8_t pending_level;

        xQueuePeek(
            button_queue,
            &pending_level,
            pdMS_TO_TICKS(POLL_INTERVAL_MS)
        );
    }
}

/* MAIN APPLICATION */

void app_main(void)
{
    ESP_LOGI(TAG, "Smart Fan Firebase System Starting...");

    /* Initialize NVS. */

    esp_err_t ret = nvs_flash_init();

    if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
        ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {

        ESP_ERROR_CHECK(nvs_flash_erase());

        ret = nvs_flash_init();
    }

    ESP_ERROR_CHECK(ret);

    /* Initialize LEDs and buttons. */

    ESP_ERROR_CHECK(initialize_leds());

    ESP_ERROR_CHECK(initialize_buttons());

    led_mutex = xSemaphoreCreateMutex();

    ESP_ERROR_CHECK(
        led_mutex != NULL ? ESP_OK : ESP_ERR_NO_MEM
    );

    set_fan_power_level(0);

    /* Create a one-item queue for the latest button selection. */

    button_queue = xQueueCreate(
        BUTTON_QUEUE_LENGTH,
        sizeof(uint8_t)
    );

    ESP_ERROR_CHECK(
        button_queue != NULL ? ESP_OK : ESP_ERR_NO_MEM
    );

    /* Initialize Wi-Fi. */

    initialize_wifi();

    /* Start physical button task. */

    BaseType_t button_result = xTaskCreate(
        button_task,
        "button_task",
        3072,
        NULL,
        4,
        NULL
    );

    ESP_ERROR_CHECK(
        button_result == pdPASS ? ESP_OK : ESP_FAIL
    );

    /* Start Firebase task. */

    BaseType_t firebase_result = xTaskCreate(
        firebase_task,
        "firebase_task",
        8192,
        NULL,
        5,
        NULL
    );

    ESP_ERROR_CHECK(
        firebase_result == pdPASS ? ESP_OK : ESP_FAIL
    );

    ESP_LOGI(TAG, "Smart Fan initialization complete.");
}
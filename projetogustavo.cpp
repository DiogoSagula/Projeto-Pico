#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/apps/mqtt.h"
#include "bsp/board.h"
#include "hardware/adc.h"

#define MQTT_HOST "35.172.255.228"
#define MQTT_TOPIC_TEMP "/diogo/240025381/temperatura"
#define MQTT_TOPIC_LED  "/diogo/240025381/led"
#define DEBOUNCE_MS 250

#define WIFI_SSID "POCO X3 Pro"
#define WIFI_PASS "diogo123"

static volatile bool mqtt_conectado = false;
static volatile int32_t led_intervalo = 0;

static mqtt_connect_client_info_t mqtt_info = {
    "", NULL, NULL, 60, NULL, NULL, 0, 0
};

static void mqtt_req_cb(void *arg, err_t err) {
    printf("[MQTT] Req: %d\n", err);
}

static void mqtt_pub_cb(void *arg, const char *topic, uint32_t len) {
    printf("[MQTT] Pub: %s (%u bytes)\n", topic, len);
}

static void mqtt_data_cb(void *arg, const uint8_t *data, uint16_t len, uint8_t flags) {
    char buf[64];
    
    if (len >= sizeof(buf)) {
        led_intervalo = 0;
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
        return;
    }

    memcpy(buf, data, len);
    buf[len] = '\0';

    char *p = buf;
    while (*p && isspace((unsigned char)*p)) p++;
    
    char *end = p + strlen(p);
    while (end > p && isspace((unsigned char)*(end - 1))) end--;
    *end = '\0';

    char *eptr;
    long val = strtol(p, &eptr, 10);
    
    if (*p && !*eptr && val > 0 && val <= INT32_MAX) {
        led_intervalo = (int32_t)val;
        printf("[LED] Intervalo: %ld s\n", val);
    } else {
        led_intervalo = 0;
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
    }
}

static void mqtt_conn_cb(mqtt_client_t *client, void *arg, mqtt_connection_status_t status) {
    if (status == MQTT_CONNECT_ACCEPTED) {
        mqtt_conectado = true;
        mqtt_subscribe(client, MQTT_TOPIC_LED, 0, mqtt_req_cb, NULL);
        printf("[MQTT] Conectado\n");
    } else {
        mqtt_conectado = false;
    }
}

static float get_temp(void) {
    const float scale = 3.3f / 4096.0f;
    uint16_t raw = adc_read();
    float voltage = raw * scale;
    return 27.0f - (voltage - 0.706f) / 0.001721f;
}

int main() {
    stdio_init_all();
    sleep_ms(3000);

    if (cyw43_arch_init() != 0) {
        printf("[ERR] Wi-Fi init failed\n");
        return -1;
    }

    cyw43_arch_enable_sta_mode();
    printf("[INIT] Conectando Wi-Fi...\n");

    if (cyw43_arch_wifi_connect_timeout_ms(WIFI_SSID, WIFI_PASS, CYW43_AUTH_WPA2_AES_PSK, 30000)) {
        printf("[ERR] Wi-Fi connect failed\n");
        return -1;
    }

    printf("[OK] Wi-Fi conectado\n");

    adc_init();
    adc_set_temp_sensor_enabled(true);
    adc_select_input(4);

    ip_addr_t mqtt_addr;
    ip4addr_aton(MQTT_HOST, &mqtt_addr);

    mqtt_client_t *mqtt = mqtt_client_new();
    if (!mqtt) {
        printf("[ERR] MQTT client creation failed\n");
        return -1;
    }

    mqtt_set_inpub_callback(mqtt, mqtt_pub_cb, mqtt_data_cb, NULL);

    if (mqtt_client_connect(mqtt, &mqtt_addr, 1883, mqtt_conn_cb, NULL, &mqtt_info) != ERR_OK) {
        printf("[ERR] MQTT connect failed\n");
        return -1;
    }

    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);

    uint32_t last_btn = 0;
    uint32_t last_led_toggle = to_ms_since_boot(get_absolute_time());
    bool led_state = false;

    while (1) {
        uint32_t now = to_ms_since_boot(get_absolute_time());

        if (board_button_read() && (now - last_btn) > DEBOUNCE_MS) {
            last_btn = now;
            if (mqtt_conectado) {
                float temp = get_temp();
                char msg[32];
                snprintf(msg, sizeof(msg), "%.2f", temp);
                mqtt_publish(mqtt, MQTT_TOPIC_TEMP, msg, strlen(msg), 0, 0, mqtt_req_cb, NULL);
                printf("[TEMP] %s C\n", msg);
            }
        }

        if (led_intervalo > 0) {
            if ((now - last_led_toggle) >= (uint32_t)led_intervalo * 1000) {
                last_led_toggle = now;
                led_state = !led_state;
                cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, led_state);
            }
        } else {
            led_state = false;
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
            last_led_toggle = now;
        }

        sleep_ms(50);
    }
}
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* Bibliotecas do Raspberry Pi Pico SDK e lwIP para rede/MQTT */
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/apps/mqtt.h"
#include "bsp/board.h"
#include "hardware/adc.h"

/* Configurações do MQTT */
#define MQTT_HOST "35.172.255.228"
#define MQTT_TOPIC_TEMP "/diogo/240025381/temperatura"
#define MQTT_TOPIC_LED  "/diogo/240025381/led"

/* Tempo de debounce para o botão em milissegundos */
#define DEBOUNCE_MS 250

/* Credenciais do Wi-Fi (Nota: Em projetos reais, evite hardcode de senhas) */
#define WIFI_SSID "POCO X3 Pro"
#define WIFI_PASS "diogo123"

/* Variáveis globais voláteis pois podem ser alteradas dentro de callbacks (interrupções lógicas) */
static volatile bool mqtt_conectado = false;
static volatile int32_t led_intervalo = 0;

/* Estrutura de informações do cliente MQTT (vazia/padrão para conexões não autenticadas) */
static mqtt_connect_client_info_t mqtt_info = {
    "", NULL, NULL, 60, NULL, NULL, 0, 0
};

/* Callback de requisição MQTT: Chamado após tentar publicar ou assinar um tópico */
static void mqtt_req_cb(void *arg, err_t err) {
    printf("[MQTT] Req: %d\n", err);
}

/* Callback de publicação MQTT: Chamado quando chega uma mensagem de um tópico assinado */
static void mqtt_pub_cb(void *arg, const char *topic, uint32_t len) {
    printf("[MQTT] Pub: %s (%u bytes)\n", topic, len);
}

/* Callback de dados MQTT: Processa o payload (conteúdo) da mensagem recebida */
static void mqtt_data_cb(void *arg, const uint8_t *data, uint16_t len, uint8_t flags) {
    char buf[64];
    
    // Evita buffer overflow garantindo que a mensagem caiba na nossa variável
    if (len >= sizeof(buf)) {
        led_intervalo = 0;
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
        return;
    }

    // Copia os dados recebidos para o buffer local e adiciona o terminador de string (null-terminator)
    memcpy(buf, data, len);
    buf[len] = '\0';

    /* Lógica para remover espaços em branco no início e no fim da string recebida */
    char *p = buf;
    // Avança o ponteiro 'p' enquanto o caractere atual for um espaço em branco
    while (*p && isspace((unsigned char)*p)) p++;
    
    char *end = p + strlen(p);
    // Retrocede o ponteiro 'end' removendo espaços no final da string
    while (end > p && isspace((unsigned char)*(end - 1))) end--;
    *end = '\0';

    /* Conversão segura da string para número inteiro (long) usando strtol */
    char *eptr;
    long val = strtol(p, &eptr, 10);
    
    // Valida se a conversão foi bem-sucedida (*p deve não ser nulo e *eptr deve estar no fim da string)
    // Além disso, garante que o valor é positivo e menor que o máximo permitido para int32
    if (*p && !*eptr && val > 0 && val <= INT32_MAX) {
        led_intervalo = (int32_t)val;
        printf("[LED] Intervalo: %ld s\n", val);
    } else {
        // Se a mensagem for inválida, desliga o LED e zera o intervalo
        led_intervalo = 0;
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
    }
}

/* Callback de conexão MQTT: Gerencia o status da conexão com o broker */
static void mqtt_conn_cb(mqtt_client_t *client, void *arg, mqtt_connection_status_t status) {
    if (status == MQTT_CONNECT_ACCEPTED) {
        mqtt_conectado = true;
        // Ao conectar com sucesso, assina o tópico de controle do LED
        mqtt_subscribe(client, MQTT_TOPIC_LED, 0, mqtt_req_cb, NULL);
        printf("[MQTT] Conectado\n");
    } else {
        mqtt_conectado = false;
    }
}

/* Função para ler a temperatura do sensor interno do RP2040 */
static float get_temp(void) {
    // A referência de tensão típica é 3.3V e o ADC tem 12 bits de resolução (4096 valores)
    const float scale = 3.3f / 4096.0f;
    uint16_t raw = adc_read();
    float voltage = raw * scale;
    
    // Fórmula de conversão do datasheet do RP2040:
    // T = 27 - (V - 0.706) / 0.001721
    return 27.0f - (voltage - 0.706f) / 0.001721f;
}

int main() {
    stdio_init_all();
    sleep_ms(3000); // Aguarda 3 segundos para estabilizar o console serial

    /* Inicialização do chip de rede (CYW43) do Raspberry Pi Pico W */
    if (cyw43_arch_init() != 0) {
        printf("[ERR] Wi-Fi init failed\n");
        return -1;
    }

    // Coloca o Wi-Fi em modo Station (cliente) e tenta conectar
    cyw43_arch_enable_sta_mode();
    printf("[INIT] Conectando Wi-Fi...\n");

    if (cyw43_arch_wifi_connect_timeout_ms(WIFI_SSID, WIFI_PASS, CYW43_AUTH_WPA2_AES_PSK, 30000)) {
        printf("[ERR] Wi-Fi connect failed\n");
        return -1;
    }
    printf("[OK] Wi-Fi conectado\n");

    /* Configuração do ADC para o sensor de temperatura interno (Canal 4) */
    adc_init();
    adc_set_temp_sensor_enabled(true);
    adc_select_input(4);

    /* Conversão do IP do broker MQTT de string para a estrutura exigida pelo lwIP */
    ip_addr_t mqtt_addr;
    ip4addr_aton(MQTT_HOST, &mqtt_addr);

    /* Criação e configuração do cliente MQTT */
    mqtt_client_t *mqtt = mqtt_client_new();
    if (!mqtt) {
        printf("[ERR] MQTT client creation failed\n");
        return -1;
    }

    // Registra as callbacks que lidarão com o recebimento de mensagens
    mqtt_set_inpub_callback(mqtt, mqtt_pub_cb, mqtt_data_cb, NULL);

    // Inicia a conexão com o broker MQTT (porta padrão 1883)
    if (mqtt_client_connect(mqtt, &mqtt_addr, 1883, mqtt_conn_cb, NULL, &mqtt_info) != ERR_OK) {
        printf("[ERR] MQTT connect failed\n");
        return -1;
    }

    // Garante que o LED inicie desligado
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);

    /* Variáveis para controle de tempo não-bloqueante (evita o uso de sleep_ms no loop principal) */
    uint32_t last_btn = 0;
    uint32_t last_led_toggle = to_ms_since_boot(get_absolute_time());
    bool led_state = false;

    while (1) {
        // Captura o tempo atual em milissegundos
        uint32_t now = to_ms_since_boot(get_absolute_time());

        /* 1. Rotina de Leitura do Botão e Envio da Temperatura */
        // Lê o botão físico e verifica se o tempo desde a última leitura é maior que o DEBOUNCE_MS
        if (board_button_read() && (now - last_btn) > DEBOUNCE_MS) {
            last_btn = now;
            
            if (mqtt_conectado) {
                float temp = get_temp();
                char msg[32];
                // Formata a temperatura com 2 casas decimais
                snprintf(msg, sizeof(msg), "%.2f", temp);
                
                // Publica a temperatura no tópico MQTT
                mqtt_publish(mqtt, MQTT_TOPIC_TEMP, msg, strlen(msg), 0, 0, mqtt_req_cb, NULL);
                printf("[TEMP] %s C\n", msg);
            }
        }

        /* 2. Rotina de Piscar o LED (Blink) baseada na mensagem recebida via MQTT */
        if (led_intervalo > 0) {
            // Verifica se o tempo decorrido atingiu o intervalo configurado (convertido para milissegundos)
            if ((now - last_led_toggle) >= (uint32_t)led_intervalo * 1000) {
                last_led_toggle = now;
                led_state = !led_state; // Alterna o estado do LED
                cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, led_state);
            }
        } else {
            // Se o intervalo for 0 (ou inválido), mantém o LED forçadamente apagado
            led_state = false;
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
            last_led_toggle = now;
        }

        // Pequeno atraso para não sobrecarregar a CPU (cedendo tempo para tarefas de rede do lwIP operarem em background)
        sleep_ms(50);
    }
}

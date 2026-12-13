#include "gpio_button_handler.h" // Questo dovrebbe includere main.h se hai seguito i consigli
#include "config.h"
#include "esp_log.h"
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
// #include "esp_check.h" // Includi se usi ESP_RETURN_ON_FALSE o simili

// Non ridefinire gli endpoint qui se sono in main.h (incluso tramite gpio_handler.h)

static const char *TAG_GPIO_HANDLER = "gpio_handler"; // Tag univoco per i log


esp_err_t gpio_handler_init_buttons(void) {
    // Assicurati che RESET_GPIO sia definiti in main.h e siano validi.
    // E che non siano in conflitto con i pin dei relay!
    uint64_t pin_mask = 0;
    bool reset_pin_valid = GPIO_IS_VALID_GPIO(RESET_GPIO);
   

    if (reset_pin_valid) {
        pin_mask |= (1ULL << RESET_GPIO);
    } else {
        ESP_LOGW(TAG_GPIO_HANDLER, "RESET_GPIO (%d) non è un pin GPIO valido!", RESET_GPIO);
    }

    
    if (pin_mask == 0) {
        ESP_LOGW(TAG_GPIO_HANDLER, "Nessun pin valido per i pulsanti da inizializzare.");
        return ESP_OK; // O un errore se ti aspetti sempre almeno un pulsante
    }

    gpio_config_t io_conf = {
        .pin_bit_mask = pin_mask,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE, // Assumendo pulsanti verso massa
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t ret = gpio_config(&io_conf);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG_GPIO_HANDLER, "GPIOs per i pulsanti inizializzati.");
    } else {
        ESP_LOGE(TAG_GPIO_HANDLER, "Errore inizializzazione GPIO pulsanti: %s", esp_err_to_name(ret));
    }
    return ret;
}



esp_err_t gpio_handler_init_all(void) {
    ESP_LOGI(TAG_GPIO_HANDLER, "Inizializzazione di tutti i GPIO gestiti...");
    
    esp_err_t ret_buttons = gpio_handler_init_buttons();
    if (ret_buttons != ESP_OK) {
        ESP_LOGE(TAG_GPIO_HANDLER, "Fallimento inizializzazione GPIO buttons.");
        return ret_buttons;
    }
    ESP_LOGI(TAG_GPIO_HANDLER, "Tutti i GPIO gestiti inizializzati con successo.");
    return ESP_OK;
}


bool gpio_handler_is_factory_reset_active(void) {
    if (GPIO_IS_VALID_GPIO(RESET_GPIO)) {
        return (gpio_get_level(RESET_GPIO) == 0); // Assumendo che attivo sia logica LOW
    }
    ESP_LOGW(TAG_GPIO_HANDLER, "Pin RESET_GPIO (%d) non è valido, impossibile controllare factory reset.", RESET_GPIO);
    return false;
}


bool gpio_handler_factory_reset_held(uint32_t hold_ms) {
    // Sample period: short enough to react quickly, long enough to ride over contact bounce
    // (one LOW sample is never enough, the level must stay LOW for the whole window).
    const uint32_t sample_ms = 20;

    if (!gpio_handler_is_factory_reset_active()) {
        return false;
    }
    ESP_LOGI(TAG_GPIO_HANDLER, "Pulsante reset premuto: tenere premuto per %" PRIu32 " ms per il factory reset", hold_ms);
    for (uint32_t elapsed = 0; elapsed < hold_ms; elapsed += sample_ms) {
        vTaskDelay(pdMS_TO_TICKS(sample_ms));
        if (!gpio_handler_is_factory_reset_active()) {
            ESP_LOGI(TAG_GPIO_HANDLER, "Pulsante rilasciato prima del tempo: factory reset annullato");
            return false;
        }
    }
    return true;
}

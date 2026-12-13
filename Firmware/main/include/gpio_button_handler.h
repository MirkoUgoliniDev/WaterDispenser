#ifndef GPIO_HANDLER_H
#define GPIO_HANDLER_H

// Includi il tuo file di configurazione centralizzato
// Assicurati che il percorso sia corretto se config.h non è in main/include/
// Se config.h è in main/include/ (come questo file), allora "config.h" è corretto.
// Se config.h è in main/ e questo è in main/include/, usa "../config.h"
// o assicurati che "main/" sia negli include path del compilatore.
#include "config.h"       // <<< Per accedere ai define dei PIN GPIO e degli ENDPOINT

#include "driver/gpio.h"  // Per gpio_num_t, gpio_config_t, ecc.
#include <stdbool.h>      // Per il tipo bool
#include "esp_err.h"       // Per esp_err_t
#include <stdint.h>

// I define dei PIN GPIO (RELAYX_GPIO, RESET_GPIO, BUTTON_GPIO)
// e degli ENDPOINT (HA_ESP_ENDPOINT_RELAYX) sono ora centralizzati in config.h
// Quindi, NON definirli di nuovo qui.

/**
 * @brief Inizializza tutti i GPIO gestiti da questo modulo (relay e pulsanti).
 * Chiama internamente gpio_handler_init_relays() e gpio_handler_init_buttons().
 * @return ESP_OK se successo, altrimenti un codice di errore.
 */
esp_err_t gpio_handler_init_all(void);



/**
 * @brief Inizializza specificamente i GPIO per i pulsanti (es. factory reset).
 * @return ESP_OK se successo, altrimenti un codice di errore.
 */
esp_err_t gpio_handler_init_buttons(void);


/**
 * @brief Legge lo stato del pin di factory reset.
 *
 * @return true se il reset è attivo (es. pin a LOW, a seconda della logica), false altrimenti.
 */
bool gpio_handler_is_factory_reset_active(void);

/**
 * @brief Debounced factory-reset request check.
 *
 * Returns true only if the reset button is LOW now and stays LOW for the whole hold_ms window
 * (sampled every 20 ms). A bounce, a short press or a released button returns false. Blocks the
 * caller for at most hold_ms. gpio_handler_init_buttons() must have been called first.
 *
 * @param hold_ms Minimum continuous press time in milliseconds.
 */
bool gpio_handler_factory_reset_held(uint32_t hold_ms);

#endif // GPIO_HANDLER_H

#ifndef MAIN_H
#define MAIN_H


#include "esp_zigbee_core.h"



/* Zigbee Device Config macro */
#define ESP_ZB_ZED_CONFIG()                                         \
    {                                                               \
        .esp_zb_role = ESP_ZB_DEVICE_TYPE_ED,                       \
        .install_code_policy = INSTALLCODE_POLICY_ENABLE,           \
        .nwk_cfg.zed_cfg = {                                        \
            .ed_timeout = ED_AGING_TIMEOUT,                         \
            .keep_alive = ED_KEEP_ALIVE,                            \
        },                                                          \
    }

#define ESP_ZB_DEFAULT_RADIO_CONFIG()                           \
    {                                                           \
        .radio_mode = ZB_RADIO_MODE_NATIVE,                     \
    }

#define ESP_ZB_DEFAULT_HOST_CONFIG()                            \
    {                                                           \
        .host_connection_mode = ZB_HOST_CONNECTION_MODE_NONE,   \
    }

    



// --- PROTOTIPI DELLE FUNZIONI DA MAIN.C ---


/**
 * @brief Punto di ingresso principale dell'applicazione.
 */
void app_main(void);

/**
 * @brief Inizializza il modulo del sensore di flusso.
 */
void inizialize_flow_sensor(void);

/**
 * @brief Inizializza il modulo del sensore di pressione.
 */
void inizialize_pressure_sensor(void);

/**
 * @brief Inizializza il modulo del sensore della batteria.
 */
void inizialize_battery_sensor(void);



/**
 * @brief Inizializza il modulo delle valvole bistabili E garantisce la loro chiusura iniziale.
 * @return ESP_OK se l'inizializzazione e la chiusura iniziale hanno successo.
 * Un codice di errore altrimenti.
 */
esp_err_t inizialize_bistable_valves(void); 






/**
 * @brief Gestore dei segnali dell'applicazione Zigbee.
 * Chiamato dallo stack Zigbee per notificare eventi di rete e altri segnali.
 *
 * @param signal_struct Struttura contenente informazioni sul segnale.
 */
void esp_zb_app_signal_handler(esp_zb_app_signal_t *signal_struct);




#endif // MAIN_H

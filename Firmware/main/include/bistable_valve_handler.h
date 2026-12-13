#ifndef BISTABLE_VALVE_HANDLER_H
#define BISTABLE_VALVE_HANDLER_H

// Assumiamo che config.h (o main.h se config.h è incluso lì) 
// contenga le definizioni dei pin GPIO per i DRV8833.
// Se il tuo file di configurazione si chiama diversamente o è in un percorso specifico,
// adatta l'include. Se è in main/include/config.h, allora va bene così.
// Se i define sono in main.h, allora #include "main.h"

#include "config.h" 
#include "driver/gpio.h"
#include "esp_err.h"
#include <stdbool.h>

// Durata dell'impulso per le elettrovalvole bistabili (in millisecondi)
// Il tuo requisito è "almeno 30ms". 50ms dà un po' di margine.
#define VALVE_PULSE_DURATION_MS 50 

// Identificatori per le 5 valvole
typedef enum {
    VALVE_ID_1 = 0, // Corrisponde a DRV1_AIN1/AIN2
    VALVE_ID_2,     // Corrisponde a DRV1_BIN1/BIN2
    VALVE_ID_3,     // Corrisponde a DRV2_AIN1/AIN2
    VALVE_ID_4,     // Corrisponde a DRV2_BIN1/BIN2
    VALVE_ID_5,     // Corrisponde a DRV3_AIN1/AIN2
    VALVE_ID_COUNT  // Numero totale di valvole (utile per cicli e array)
} bistable_valve_id_t;

/**
 * @brief Inizializza i pin GPIO per il controllo delle elettrovalvole bistabili.
 * Configura i 10 pin di controllo (xIN1/xIN2 per 5 H-bridge) e
 * il pin nSLEEP comune come output.
 * Inizialmente, i driver DRV8833 vengono messi in modalità sleep (nSLEEP LOW),
 * e tutti i pin di controllo delle valvole vengono impostati a LOW (coast).
 *
 * @return ESP_OK se l'inizializzazione ha successo, altrimenti un codice di errore ESP-IDF.
 */
esp_err_t bistable_valve_handler_init(void);

/**
 * @brief Attiva tutti i driver DRV8833 portando il pin nSLEEP comune a HIGH.
 * È consigliabile attendere un breve periodo (t_WAKE, circa 1-2ms) dopo questa chiamata
 * prima di inviare comandi di pilotaggio ai pin xIN. Questa funzione include un breve delay.
 */
void bistable_valve_handler_enable_drivers(void);

/**
 * @brief Disattiva tutti i driver DRV8833 portando il pin nSLEEP comune a LOW.
 * Questo mette i chip DRV8833 in modalità sleep a basso consumo.
 */
void bistable_valve_handler_disable_drivers(void);

/**
 * @brief Imposta lo stato di una specifica elettrovalvola (aperta o chiusa).
 * Questa funzione gestisce l'attivazione dei driver (nSLEEP), l'invio dell'impulso
 * con la polarità corretta per l'azione desiderata, l'attesa per la durata dell'impulso,
 * e la successiva disattivazione dell'alimentazione alla bobina della valvola (coast).
 * Infine, rimette i driver in sleep.
 *
 * @param valve_id L'ID della valvola da controllare (da VALVE_ID_1 a VALVE_ID_5).
 * @param open_command true per inviare l'impulso di APERTURA, false per inviare l'impulso di CHIUSURA.
 * (Nota: la valvola è bistabile, questo invia solo l'impulso per cambiare stato).
 * @return ESP_OK se il comando è stato inviato con successo.
 * @return ESP_ERR_INVALID_ARG se valve_id non è valido.
 */
esp_err_t bistable_valve_pulse(bistable_valve_id_t valve_id, bool open_command);


/**
 * @brief De-inizializza i GPIO usati dal valve handler (opzionale).
 * Potrebbe resettare i pin GPIO se necessario.
 */
void bistable_valve_handler_deinit(void); 

#endif // BISTABLE_VALVE_HANDLER_H

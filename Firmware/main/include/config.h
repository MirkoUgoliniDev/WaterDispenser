#ifndef CONFIG_H
#define CONFIG_H

/* Zigbee channels */
// Scan all 2.4 GHz channels (11-26) when joining. A single fixed channel (formerly 11 only)
// prevents joining a coordinator that runs on any other channel (ZHA often uses 15/20/25).
// To pin a channel for testing use e.g. (1l << 11).
#define ESP_ZB_PRIMARY_CHANNEL_MASK     ESP_ZB_TRANSCEIVER_ALL_CHANNELS_MASK


/* Zigbee configuration */
#define INSTALLCODE_POLICY_ENABLE       false
#define ED_AGING_TIMEOUT                ESP_ZB_ED_AGING_TIMEOUT_64MIN
#define ED_KEEP_ALIVE                   3000


/* Endpoint IDs */
#define HA_ESP_ENDPOINT_GENERAL         1   // Info dispositivo (Basic, Identify)
#define HA_ESP_ENDPOINT_RELAY1          2   // Relè 1
#define HA_ESP_ENDPOINT_RELAY2          3   // Relè 2
#define HA_ESP_ENDPOINT_RELAY3          4   // Relè 3
#define HA_ESP_ENDPOINT_RELAY4          5   // Relè 4
#define HA_ESP_ENDPOINT_RELAY5          6   // Relè 5
#define HA_ESP_SENSOR_PRESSURE_ENDPOINT 7   // Sensore di Pressione
#define HA_ESP_SENSOR_FLOW_ENDPOINT     8   // Sensore di Flusso
#define HA_ESP_BATTERY_ENDPOINT         9   // Stato Batteria


/* GPIOs INPUTS (Digital) */
/**
 * @brief Pin GPIO per il pulsante di factory reset.
 * Sull'ESP32-C6 (QFN40), GPIO14 è un pin generico.
 */
#define RESET_GPIO  (GPIO_NUM_14) // Pin per Factory Reset

/**
 * @brief Pin GPIO per il sensore di flusso (input digitale).
 * Sull'ESP32-C6 (QFN40), GPIO3 è un pin generico (anche ADC1_CH3, ma usabile come digitale).
 * Evita pin come 8 (LED), 12/13 (USB), 16/17 (UART0), 24-30 (SPI Flash).
 */
#define DEFAULT_FLOW_SENSOR_PIN    (GPIO_NUM_3) // Pin per Flussostato (input digitale)


/* GPIOs ANALOG INPUTS */
/**
 * @brief Pin GPIO a cui è collegato il sensore di pressione.
 * Sull'ESP32-C6 (QFN40), GPIO1 è un pin generico che supporta ADC1_CHANNEL_1.
 */
#define DEFAULT_PRESSURE_SENSOR_GPIO   (GPIO_NUM_1) // GPIO1 = ADC1_CH1
/**
 * @brief Canale ADC effettivo utilizzato per il sensore di pressione.
 * Sull'ESP32-C6, GPIO1 corrisponde a ADC1_CHANNEL_1.
 */
#define DEFAULT_PRESSURE_ADC_CHANNEL  (ADC_CHANNEL_1)

/**
 * @brief Pin GPIO a cui è collegato il sensore batteria.
 * Sull'ESP32-C6 (QFN40), GPIO2 è un pin generico che supporta ADC1_CHANNEL_2.
 */
#define DEFAULT_BATTERY_SENSOR_GPIO  (GPIO_NUM_2) // GPIO2 = ADC1_CH2
/**
 * @brief Canale ADC effettivo utilizzato per il sensore di batteria.
 * Sull'ESP32-C6, GPIO2 corrisponde a ADC1_CHANNEL_2.
 */
#define DEFAULT_BATTERY_ADC_CHANNEL  (ADC_CHANNEL_2)



/* GPIOs DRV8833 OUTPUTS */
/**
 * @brief Pin GPIO comune nSLEEP per i driver DRV8833.
 * Sull'ESP32-C6 (QFN40), GPIO4 è un pin generico (anche Strapping/JTAG/ADC1_CH4).
 * Evita pin problematici (8,12,13,16,17,24-30).
 * PCB rev 0.2: R17 (100k) pulls nSLEEP low, so the DRV8833s stay asleep during reset and boot.
 */
#define COMMON_NSLEEP_GPIO  (GPIO_NUM_4) // Common nSLEEP

// DRV8833 - Chip 1 (Valvola 1 e 2)
#define DRV1_AIN1_GPIO      (GPIO_NUM_5) // H-Bridge A, Input 1 (Valvola 1)
#define DRV1_AIN2_GPIO      (GPIO_NUM_6) // H-Bridge A, Input 2 (Valvola 1)

#define DRV1_BIN1_GPIO      (GPIO_NUM_7) // H-Bridge B, Input 1 (Valvola 2)
// Valve 2 IN2 was on GPIO9 (BOOT strapping pin, 10k pull-up + BOOT button): moved to GPIO0 in PCB rev 0.2.
// GPIO0 is free because the RTC clock uses the internal RC oscillator (no 32 kHz crystal on GPIO0/1).
#define DRV1_BIN2_GPIO      (GPIO_NUM_0) // H-Bridge B, Input 2 (Valve 2)

// DRV8833 - Chip 2 (Valvola 3 e 4)
// GPIO10/11 non sono disponibili sul modulo ESP32-C6-MINI-1 usato nel PCB: Valvola 3 spostata su GPIO21/22.
#define DRV2_AIN1_GPIO      (GPIO_NUM_21) // H-Bridge A, Input 1 (Valvola 3)
#define DRV2_AIN2_GPIO      (GPIO_NUM_22) // H-Bridge A, Input 2 (Valvola 3)

#define DRV2_BIN1_GPIO      (GPIO_NUM_15) // H-Bridge B, Input 1 (Valvola 4) // Spostato per evitare duplicato con Reset
#define DRV2_BIN2_GPIO      (GPIO_NUM_18) // H-Bridge B, Input 2 (Valvola 4) // Spostato

// DRV8833 - Chip 3 (Valvola 5)
#define DRV3_AIN1_GPIO      (GPIO_NUM_19) // H-Bridge A, Input 1 (Valvola 5)
#define DRV3_AIN2_GPIO      (GPIO_NUM_20) // H-Bridge A, Input 2 (Valvola 5)
// I pin BIN1 e BIN2 del Chip 3 non sono usati per la quinta valvola

/**
 * @brief nFAULT comune dei tre DRV8833 (open-drain, pull-up 10k sul PCB, attivo basso).
 * Collegato sul PCB ma non ancora letto dal firmware.
 */
#define DRV_NFAULT_GPIO     (GPIO_NUM_23)

/**
 * @brief Minimum battery voltage (V) to accept an OPEN command.
 * Below this the battery may not sustain the valve pulse (about 0.5 A through the boost), and a
 * valve opened now might not be closable later. CLOSE commands are always executed.
 * On USB power the measured VBAT is the charger voltage (about 4.2 V), so opening is allowed.
 */
#define VALVE_OPEN_MIN_BATTERY_V    (3.4f)


#endif // CONFIG_H

#include "config.h"
#include "main.h"     
#include "bistable_valve_handler.h"    
#include "flow_sensor.h"   
#include "pressure_sensor.h"
#include "battery_sensor.h"
#include "gpio_button_handler.h"

#include <stdbool.h>      
#include "esp_check.h"     
#include "esp_log.h"       
#include "nvs_flash.h"    
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"     
#include "freertos/queue.h"   
#include "esp_system.h"       
#include <string.h>          
#include <stdlib.h>          
#include <time.h>            
#include <inttypes.h>        


// Include specifici per Zigbee e ZCL
#include "esp_zigbee_attribute.h"
#include <zb_config_platform.h> 
#include "zcl/esp_zigbee_zcl_command.h"
#include "zcl/esp_zigbee_zcl_on_off.h"
#include "zcl/esp_zigbee_zcl_common.h"
#include "zcl/esp_zigbee_zcl_power_config.h"
#include "zcl/esp_zigbee_zcl_pressure_meas.h"
#include "zcl/esp_zigbee_zcl_flow_meas.h"




static const char *TAG = "MAIN";


static bool network_joined = false;




static void check_factory_reset(void) {
    if (gpio_handler_is_factory_reset_active()) { // Usa la nuova funzione
        ESP_LOGI(TAG, "Factory reset triggered");
        esp_zb_nvram_erase_at_start(true);
        vTaskDelay(pdMS_TO_TICKS(3000));
        esp_restart();
    }
}








static esp_zb_cluster_list_t *create_onoff_cluster(uint8_t endpoint) {
    esp_zb_cluster_list_t *cluster_list = esp_zb_zcl_cluster_list_create();
    esp_zb_on_off_cluster_cfg_t cfg = {.on_off = false};
    esp_zb_attribute_list_t *attr_list = esp_zb_on_off_cluster_create(&cfg);
    ESP_ERROR_CHECK(esp_zb_cluster_list_add_on_off_cluster(cluster_list, attr_list, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));
    return cluster_list;
}

static esp_zb_cluster_list_t *create_pressure_sensor_cluster(int16_t *initial_value) {
    esp_zb_cluster_list_t *cluster_list = esp_zb_zcl_cluster_list_create();
    esp_zb_pressure_meas_cluster_cfg_t cfg = {
        .measured_value = *initial_value,
        .min_value = -10000,
        .max_value = 10000
    };
    esp_zb_attribute_list_t *attr_list = esp_zb_pressure_meas_cluster_create(&cfg);
    ESP_ERROR_CHECK(esp_zb_cluster_list_add_pressure_meas_cluster(cluster_list, attr_list, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));
    return cluster_list;
}

static esp_zb_cluster_list_t *create_flow_sensor_cluster(uint16_t *initial_value) {
    esp_zb_cluster_list_t *cluster_list = esp_zb_zcl_cluster_list_create();
    esp_zb_flow_meas_cluster_cfg_t cfg = {
        .measured_value = *initial_value,
        .min_value = 0,
        .max_value = 10000
    };
    esp_zb_attribute_list_t *attr_list = esp_zb_flow_meas_cluster_create(&cfg);
    ESP_ERROR_CHECK(esp_zb_cluster_list_add_flow_meas_cluster(cluster_list, attr_list, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));
    return cluster_list;
}




static void update_battery_level(void) { 
                                        
    // Ottieni la percentuale di batteria (0-200, per lo standard Zigbee)
    // direttamente dal modulo battery_sensor.
    uint8_t current_zigbee_battery_val = battery_sensor_get_zigbee_percentage();

    ESP_LOGI(TAG, "Reporting batteria a Zigbee: %d (0-200), che corrisponde a %d%%",
             current_zigbee_battery_val, current_zigbee_battery_val / 2);

    esp_err_t set_attr_err = esp_zb_zcl_set_attribute_val(
        HA_ESP_ENDPOINT_GENERAL, // Assicurati che questo sia l'endpoint corretto per il Power Config Cluster
        ESP_ZB_ZCL_CLUSTER_ID_POWER_CONFIG,
        ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
        ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID,
        &current_zigbee_battery_val, // Usa il valore letto dal modulo
        false);

    if (set_attr_err != ESP_OK) {
        ESP_LOGE(TAG, "Fallito invio attributo batteria Zigbee: %s", esp_err_to_name(set_attr_err));
    } else {
        ESP_LOGI(TAG, "Attributo batteria Zigbee inviato/aggiornato con successo: %d", current_zigbee_battery_val);
    }

}





static void battery_update_task(void *pvParameters) {
    while (true) {
        update_battery_level();
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}



static void sensor_report_task(void *pvParameters) {
    while (true) {
        // --- INIZIO MODIFICA PER LA PRESSIONE ---
        // 1. Ottieni il valore di pressione (in bar) dal modulo pressure_sensor.
        //    Questo valore sarà reale o simulato, a seconda di come il modulo
        //    è stato inizializzato in `inizialize_pressure_sensor()`.
        float pressure_bar_from_module = pressure_sensor_get_pressure_bar();

        // 2. Converti il valore float in bar nel formato int16_t desiderato per Zigbee.
        //    Esempio: se vuoi riportare bar moltiplicato per 100 (per avere due cifre decimali).
        //    Adatta la scala (il fattore 100.0f) alle tue esigenze.
        int16_t pressure_val_for_zigbee = (int16_t)(pressure_bar_from_module * 100.0f);
        // --- FINE MODIFICA PER LA PRESSIONE ---

        // --- Lettura Flusso (logica già aggiornata per usare flow_sensor) ---
        float flow_rate_L_min_from_module = flow_sensor_get_flow_rate_L_per_min();
        uint16_t flow_val_for_zigbee = (uint16_t)(flow_rate_L_min_from_module * 100.0f); // Adatta la scala!

        ESP_LOGI(TAG, "Sensor Report - Pressure: %.2f bar (Zigbee val: %d), Flow: %.2f L/min (Zigbee val: %u)",
                 pressure_bar_from_module,    // Log del valore float letto dal modulo pressione
                 pressure_val_for_zigbee,   // Log del valore int16_t inviato a Zigbee per pressione
                 flow_rate_L_min_from_module,
                 flow_val_for_zigbee);

        // Invia l'attributo della pressione (ora usa il valore dal modulo pressure_sensor)
        esp_zb_zcl_set_attribute_val(
            HA_ESP_SENSOR_PRESSURE_ENDPOINT,
            ESP_ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT,
            ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
            ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_VALUE_ID,
            &pressure_val_for_zigbee, // Usa la nuova variabile
            false);

        // Invia l'attributo del flusso (logica già aggiornata)
        esp_zb_zcl_set_attribute_val(
            HA_ESP_SENSOR_FLOW_ENDPOINT,
            ESP_ZB_ZCL_CLUSTER_ID_FLOW_MEASUREMENT,
            ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
            ESP_ZB_ZCL_ATTR_FLOW_MEASUREMENT_VALUE_ID,
            &flow_val_for_zigbee,
            false);

        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}




static void configure_sensor_reporting(void) {

    esp_zb_zcl_reporting_info_t pressure_reporting = {
        
        .direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_CLI,      
        .ep = HA_ESP_SENSOR_PRESSURE_ENDPOINT,
        .cluster_id = ESP_ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT,
        .cluster_role = ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
        .dst.profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .dst.short_addr =  0x0000,    
        .dst.endpoint = 1, 
        .attr_id = ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_VALUE_ID,
        .manuf_code = ESP_ZB_ZCL_ATTR_NON_MANUFACTURER_SPECIFIC,
        .u.send_info = {
            .min_interval = 30,
            .max_interval = 600,
            .def_min_interval = 30,
            .def_max_interval = 600,
            .delta.u16 = 5     
        }
    };
    esp_zb_zcl_update_reporting_info(&pressure_reporting);


    
    esp_zb_zcl_reporting_info_t flow_reporting = {
        .direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_CLI,      
        .ep = HA_ESP_SENSOR_FLOW_ENDPOINT,
        .cluster_id = ESP_ZB_ZCL_CLUSTER_ID_FLOW_MEASUREMENT,
        .cluster_role = ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
        .dst.profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .dst.short_addr =  0x0000,    
        .dst.endpoint = 1, 
        .attr_id = ESP_ZB_ZCL_ATTR_FLOW_MEASUREMENT_VALUE_ID,
        .manuf_code = ESP_ZB_ZCL_ATTR_NON_MANUFACTURER_SPECIFIC,
        .u.send_info = {
            .min_interval = 30,
            .max_interval = 600,
            .def_min_interval = 30,
            .def_max_interval = 600,
            .delta.u16 = 5       
        }
    };
    esp_zb_zcl_update_reporting_info(&flow_reporting);
    
}






static void configure_battery_reporting(void) {
    esp_zb_zcl_reporting_info_t battery_reporting_info = {
        .direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_CLI,  
        .ep = HA_ESP_ENDPOINT_GENERAL,
        .cluster_id = ESP_ZB_ZCL_CLUSTER_ID_POWER_CONFIG,
        .cluster_role = ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
        .dst.profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .dst.short_addr =  0x0000,    
        .dst.endpoint = 1, 
        .attr_id = ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID,
        .manuf_code = ESP_ZB_ZCL_ATTR_NON_MANUFACTURER_SPECIFIC,
        .u.send_info = {
            .min_interval = 30,
            .max_interval = 600,
            .def_min_interval = 30,
            .def_max_interval = 600,
            .delta.u8 = 2
        }
    };
    esp_zb_zcl_update_reporting_info(&battery_reporting_info);
}






static esp_err_t zb_attribute_handler(const esp_zb_zcl_set_attr_value_message_t *message) {
    esp_err_t ret = ESP_OK;
    bool desired_on_state = false; // Stato desiderato (ON/OFF) dal comando Zigbee

    ESP_RETURN_ON_FALSE(message, ESP_FAIL, TAG, "Messaggio attributo nullo");
    ESP_RETURN_ON_FALSE(message->info.status == ESP_ZB_ZCL_STATUS_SUCCESS, ESP_ERR_INVALID_ARG, TAG, "Messaggio attributo con stato errore: %d", message->info.status);

    ESP_LOGI(TAG, "Ricevuto comando Set Attribute: endpoint(ep%d), cluster(0x%04X), attribute(0x%04X), type(0x%02X)",
             message->info.dst_endpoint,
             message->info.cluster,
             message->attribute.id,
             message->attribute.data.type);

    // Controlla se il comando è per il cluster On/Off e per l'attributo OnOff
    if (message->info.cluster == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF &&
        message->attribute.id == ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID &&
        message->attribute.data.type == ESP_ZB_ZCL_ATTR_TYPE_BOOL) {

        if (message->attribute.data.value) { // Controlla che il puntatore al valore non sia NULL
            desired_on_state = *(bool *)message->attribute.data.value;
        } else {
            ESP_LOGW(TAG, "Valore attributo On/Off nullo nel messaggio.");
            // Decidi un comportamento di default, es. non fare nulla o assumere 'false'
            // Per sicurezza, potremmo non fare nulla:
            return ESP_ERR_INVALID_ARG; 
        }

        ESP_LOGI(TAG, "Comando On/Off per endpoint %d: %s",
                 message->info.dst_endpoint, desired_on_state ? "ON (APRI)" : "OFF (CHIUDI)");

        bistable_valve_id_t valve_to_control = VALVE_ID_COUNT; // Inizializza a un valore non valido

        // Mappa l'endpoint Zigbee (da config.h/main.h) all'ID della valvola bistabile
        switch (message->info.dst_endpoint) {
            case HA_ESP_ENDPOINT_RELAY1: // Assumendo che questi endpoint ora controllino le valvole bistabili
                valve_to_control = VALVE_ID_1;
                break;
            case HA_ESP_ENDPOINT_RELAY2:
                valve_to_control = VALVE_ID_2;
                break;
            case HA_ESP_ENDPOINT_RELAY3:
                valve_to_control = VALVE_ID_3;
                break;
            case HA_ESP_ENDPOINT_RELAY4:
                valve_to_control = VALVE_ID_4;
                break;
            case HA_ESP_ENDPOINT_RELAY5:
                valve_to_control = VALVE_ID_5;
                break;
            default:
                ESP_LOGW(TAG, "Endpoint %d non corrisponde a una valvola bistabile conosciuta.", message->info.dst_endpoint);
                // Non fare nulla se l'endpoint non è mappato
                break;
        }

        if (valve_to_control < VALVE_ID_COUNT) { // Se è stato trovato un ID valvola valido
            // La funzione bistable_valve_pulse si aspetta 'true' per il comando di APERTURA.
            // Se 'desired_on_state' (da Zigbee ON) significa APRIRE, allora passa 'desired_on_state'.
            // Se 'desired_on_state' (da Zigbee ON) significa CHIUDERE (improbabile ma possibile), inverti la logica.
            // Assumiamo: Zigbee ON = Apri valvola, Zigbee OFF = Chiudi valvola.
            esp_err_t pulse_ret = bistable_valve_pulse(valve_to_control, desired_on_state);
            if (pulse_ret != ESP_OK) {
                ESP_LOGE(TAG, "Errore durante l'invio dell'impulso alla valvola %d: %s", valve_to_control, esp_err_to_name(pulse_ret));
                // Potresti voler impostare 'ret' a pulse_ret qui se vuoi propagare l'errore
            }
        }
    } else {
        ESP_LOGD(TAG, "Messaggio attributo non per cluster On/Off o attributo OnOff.");
        // Gestisci altri cluster/attributi se necessario
    }

    return ret;
}




static esp_err_t zb_action_handler(esp_zb_core_action_callback_id_t callback_id, const void *message) {

    //  https://github.com/espressif/esp-zigbee-sdk/blob/e0361ff/components/esp-zigbee-lib/include/esp_zigbee_core.h
    //  https://docs.espressif.com/projects/esp-zigbee-sdk/en/latest/esp32/api-reference/zcl/esp_zigbee_zcl_command.html

    esp_err_t ret = ESP_OK;

    switch (callback_id) {

        case ESP_ZB_CORE_SET_ATTR_VALUE_CB_ID:
            ret = zb_attribute_handler((esp_zb_zcl_set_attr_value_message_t *)message);
            break;

        case ESP_ZB_CORE_REPORT_ATTR_CB_ID:
            ESP_LOGI(TAG, "Received attribute report (not handled yet)");
            break;

        case ESP_ZB_CORE_CMD_DEFAULT_RESP_CB_ID:
            
            // Controlla che il messaggio non sia NULL prima di fare il cast
            if (message == NULL) {
                ESP_LOGE(TAG, "Messaggio per Default Response è NULL");
                break;
            }

            // Esegui il cast del messaggio al tipo corretto
            const esp_zb_zcl_cmd_default_resp_message_t *default_rsp_msg =(const esp_zb_zcl_cmd_default_resp_message_t *)message;

            // Ora puoi accedere ai campi del messaggio
            ESP_LOGI(TAG, "Ricevuta Default Response:");
            // Invece di stampare l'intera struttura info, stampiamo i suoi campi specifici
            ESP_LOGI(TAG, "  src_endpoint: %d", default_rsp_msg->info.src_endpoint);
            ESP_LOGI(TAG, "  dst_endpoint: %d", default_rsp_msg->info.dst_endpoint);
            ESP_LOGI(TAG, "  cluster: 0x%04x", default_rsp_msg->info.cluster);
            ESP_LOGI(TAG, "  profile: 0x%04x", default_rsp_msg->info.profile);
            // Stampa degli altri campi
            ESP_LOGI(TAG, "  status_code: 0x%02x", default_rsp_msg->status_code);
            ESP_LOGI(TAG, "  resp_to_cmd: 0x%02x", default_rsp_msg->resp_to_cmd);

            if (default_rsp_msg->status_code == ESP_ZB_ZCL_STATUS_SUCCESS) {
                ESP_LOGI(TAG, "Il comando precedente è stato eseguito con successo.");
            } else {
                ESP_LOGW(TAG, "Il comando precedente ha fallito con stato: 0x%02x", default_rsp_msg->status_code);
                // Qui potresti voler gestire specifici codici di errore
            }

          break;
       
        default:
          ESP_LOGW(TAG, "Unhandled Zigbee action(0x%x)", callback_id);
           break;  
    }
    
    return ret;
}




void esp_zb_app_signal_handler(esp_zb_app_signal_t *signal_struct) {
    uint32_t *sig = signal_struct->p_app_signal;
    esp_err_t status = signal_struct->esp_err_status;

    ESP_LOGI(TAG, "Zigbee signal received: %lu, status: %s", (unsigned long)*sig, esp_err_to_name(status));

    if (*sig == ESP_ZB_ZDO_SIGNAL_SKIP_STARTUP) {
        ESP_LOGI(TAG, "Zigbee stack initialized, starting BDB commissioning");
        esp_zb_bdb_start_top_level_commissioning(ESP_ZB_BDB_MODE_NETWORK_STEERING);
    }

    if (*sig == ESP_ZB_BDB_SIGNAL_STEERING && status == ESP_OK) {
        ESP_LOGI(TAG, "Network steering successful!");

        network_joined = true;  // Set flag when network is joined

        update_battery_level();

        configure_battery_reporting();

        configure_sensor_reporting();


    } else if (*sig == ESP_ZB_BDB_SIGNAL_STEERING) {
        ESP_LOGW(TAG, "Network steering failed, retrying...");
        esp_zb_bdb_start_top_level_commissioning(ESP_ZB_BDB_MODE_NETWORK_STEERING);
    }
}





static esp_zb_attribute_list_t *create_basic_cluster(void) {
   size_t len = 0;


    esp_zb_basic_cluster_cfg_t basic_cluster_cfg = {
        .zcl_version = ESP_ZB_ZCL_BASIC_ZCL_VERSION_DEFAULT_VALUE,
        .power_source = 0x03  // Battery (0x03 = battery, 0x01 = mains, 0x04 = DC)
    };

    static uint32_t ApplicationVersion = 0x0002;
    static uint32_t StackVersion = 0x0004;
    static uint32_t HWVersion = 0x0003;


    // Manufacturer string
    const char *manufacturer_str = "Mirko Ugolini";
    static uint8_t ManufacturerName[32];
    len = strlen(manufacturer_str);
    ManufacturerName[0] = len;
    memcpy(&ManufacturerName[1], manufacturer_str, len);

    // Model Identifier string
    const char *model_identifier_str = "Water Dispenser";
    static uint8_t ModelIdentifier[32];
    len = strlen(model_identifier_str);
    ModelIdentifier[0] = len;
    memcpy(&ModelIdentifier[1], model_identifier_str, len);

    // Date code string
    const char *date_code_str = "20250507";
    static uint8_t DateCode[16];
    len = strlen(date_code_str);
    DateCode[0] = len;
    memcpy(&DateCode[1], date_code_str, len);


    // Build
    const char *builld_str = "01.01.01.test";
    static uint8_t BuildID[16];
    len = strlen(builld_str);
    DateCode[0] = len;
    memcpy(&BuildID[1], builld_str, len);



    // Crea il cluster e aggiunge tutti gli attributi
    esp_zb_attribute_list_t *basic_cluster = esp_zb_basic_cluster_create(&basic_cluster_cfg);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_APPLICATION_VERSION_ID, &ApplicationVersion);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_STACK_VERSION_ID, &StackVersion);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_HW_VERSION_ID, &HWVersion);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_MANUFACTURER_NAME_ID, ManufacturerName);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID, ModelIdentifier);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_DATE_CODE_ID, DateCode);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_SW_BUILD_ID, &BuildID);

    return basic_cluster;

}



static esp_zb_attribute_list_t *create_power_cluster(void) {
    esp_zb_power_config_cluster_cfg_t power_cfg = {0}; // Inizializza la configurazione
    esp_zb_attribute_list_t *power_attr = esp_zb_power_config_cluster_create(&power_cfg);

    // Definisci un valore iniziale locale per l'attributo batteria.
    // Questo valore sarà usato solo alla creazione del cluster.
    // Successivamente, verrà aggiornato con le letture reali/simulate.
    uint8_t initial_zigbee_battery_val = 0x8C; // Il tuo 70% (valore 140 in scala 0-200)
                                              // o 0x00 se preferisci partire da 0%
                                              // o 0xC8 (200) se preferisci partire da 100%

    esp_zb_power_config_cluster_add_attr(
        power_attr,
        ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID,
        &initial_zigbee_battery_val // Passa l'indirizzo della variabile locale
    );
    return power_attr;
}





static void esp_zb_task(void *pvParameters) {

    int16_t init_pressure = 1200;
    uint16_t init_flow = 10;


    ESP_LOGI(TAG, "Initializing Zigbee configuration");

    esp_zb_cfg_t zb_nwk_cfg = ESP_ZB_ZED_CONFIG();

    esp_zb_init(&zb_nwk_cfg);

    esp_zb_ep_list_t *ep_list = esp_zb_ep_list_create();

    esp_zb_endpoint_config_t general_config = {
        .endpoint = HA_ESP_ENDPOINT_GENERAL,
        .app_profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .app_device_id = ESP_ZB_HA_ON_OFF_OUTPUT_DEVICE_ID,
        .app_device_version = 0
    };


    esp_zb_cluster_list_t *general_cluster_list = esp_zb_zcl_cluster_list_create();

    esp_zb_attribute_list_t *basic_cluster = create_basic_cluster();

    esp_zb_attribute_list_t *power_cluster = create_power_cluster();

    ESP_ERROR_CHECK(esp_zb_cluster_list_add_basic_cluster(general_cluster_list, basic_cluster, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));

    ESP_ERROR_CHECK(esp_zb_cluster_list_add_power_config_cluster(general_cluster_list, power_cluster, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));
    
    esp_zb_ep_list_add_ep(ep_list, general_cluster_list, general_config);

    for (uint8_t ep = HA_ESP_ENDPOINT_RELAY1; ep <= HA_ESP_ENDPOINT_RELAY5; ep++) {
        esp_zb_endpoint_config_t relay_config = {
            .endpoint = ep,
            .app_profile_id = ESP_ZB_AF_HA_PROFILE_ID,
            .app_device_id = ESP_ZB_HA_ON_OFF_OUTPUT_DEVICE_ID,
            .app_device_version = 0
        };
        esp_zb_ep_list_add_ep(ep_list, create_onoff_cluster(ep), relay_config);
    }

    
   
    esp_zb_endpoint_config_t pressure_config = {  
        .endpoint = HA_ESP_SENSOR_PRESSURE_ENDPOINT,
        .app_profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .app_device_id = ESP_ZB_HA_SIMPLE_SENSOR_DEVICE_ID, 
        .app_device_version = 0
    };
    esp_zb_ep_list_add_ep(ep_list, create_pressure_sensor_cluster(&init_pressure), pressure_config);



    esp_zb_endpoint_config_t flow_config = {
        .endpoint = HA_ESP_SENSOR_FLOW_ENDPOINT,
        .app_profile_id = ESP_ZB_AF_HA_PROFILE_ID,
    
        .app_device_id = ESP_ZB_HA_SIMPLE_SENSOR_DEVICE_ID, 
        .app_device_version = 0
    }; 
    esp_zb_ep_list_add_ep(ep_list, create_flow_sensor_cluster(&init_flow), flow_config);
    
   
    esp_zb_device_register(ep_list);


    esp_zb_core_action_handler_register(zb_action_handler);

    esp_zb_set_primary_network_channel_set(ESP_ZB_PRIMARY_CHANNEL_MASK);

    ESP_ERROR_CHECK(esp_zb_start(false));


    esp_zb_stack_main_loop();

}






void inizialize_flow_sensor(){

bool usare_dati_simulati_per_flusso = DEFAULT_SIMULATE_DATA; // Prende il default da flow_sensor.h
// OPPURE, per forzare una modalità specifica durante lo sviluppo:
// usare_dati_simulati_per_flusso = true;  // Per testare la simulazione
// usare_dati_simulati_per_flusso = false; // Per testare con il sensore reale

gpio_num_t pin_sensore_flusso;

if (usare_dati_simulati_per_flusso) {
    ESP_LOGI(TAG, "FLOW SENSOR: Configurazione per DATI SIMULATI.");
    // Anche se il pin non verrà usato attivamente, passiamo il default o NC.
    // La logica interna di flow_sensor_init_and_start salterà la config GPIO.
    pin_sensore_flusso = DEFAULT_FLOW_SENSOR_PIN; // o GPIO_NUM_NC
} else {
    ESP_LOGI(TAG, "FLOW SENSOR: Configurazione per DATI REALI.");
    pin_sensore_flusso = DEFAULT_FLOW_SENSOR_PIN; // Assicurati che sia il pin corretto!
}

esp_err_t flow_init_status = flow_sensor_init_and_start(
    pin_sensore_flusso,
    DEFAULT_K_FACTOR_PULSES_PER_LITER, // Usa il K-factor di default da flow_sensor.h
    DEFAULT_CALCULATION_INTERVAL_MS,   // Usa l'intervallo di default da flow_sensor.h
    usare_dati_simulati_per_flusso
);

if (flow_init_status != ESP_OK) {
    ESP_LOGE(TAG, "FLOW SENSOR: Impossibile inizializzare il modulo: %s", esp_err_to_name(flow_init_status));
    // Gestisci l'errore come preferisci (es. non avviare task dipendenti)
} else {
    if (usare_dati_simulati_per_flusso) {
        ESP_LOGI(TAG, "FLOW SENSOR: Modulo inizializzato in MODALITA' SIMULAZIONE.");
    } else {
        ESP_LOGI(TAG, "FLOW SENSOR: Modulo inizializzato in MODALITA' REALE.");
    }
}


}




void inizialize_pressure_sensor() {
    // Scegli se usare dati simulati o reali per la pressione.
    bool usare_dati_simulati_per_pressione = DEFAULT_PRESSURE_SIMULATE_DATA; // Dall'header pressure_sensor.h
    // OPPURE:
    // bool usare_dati_simulati_per_pressione = true;  // Per forzare la simulazione
    // bool usare_dati_simulati_per_pressione = false; // Per forzare i dati reali

    ESP_LOGI(TAG, "PRESSURE SENSOR: Configurazione per dati %s.",
             usare_dati_simulati_per_pressione ? "SIMULATI" : "REALI");

    // Chiama la funzione di init del modulo pressure_sensor usando i DEFAULT.
    // La nuova firma di pressure_sensor_init_and_start è:
    // esp_err_t pressure_sensor_init_and_start(
    //     adc_channel_t adc_channel,
    //     adc_atten_t atten,
    //     int voltage_mv_at_adc_min, // Tensione AL PIN ADC per min_bar
    //     int voltage_mv_at_adc_max, // Tensione AL PIN ADC per max_bar
    //     float pressure_min_bar,
    //     float pressure_max_bar,
    //     uint32_t read_interval_ms,
    //     bool simulate_data
    // );
    // Nota: ADC_UNIT e ADC_BITWIDTH sono ora gestiti internamente o presi dai default
    // dentro pressure_sensor.c quando si configura adc_reader.

    esp_err_t pressure_init_status = pressure_sensor_init_and_start(
        DEFAULT_PRESSURE_ADC_CHANNEL,       // Canale ADC specifico per la pressione
        DEFAULT_PRESSURE_ADC_ATTEN,         // Attenuazione specifica
        DEFAULT_PRESSURE_VOLTAGE_MV_AT_ADC_MIN, // NUOVO NOME DEFINE
        DEFAULT_PRESSURE_VOLTAGE_MV_AT_ADC_MAX, // NUOVO NOME DEFINE
        DEFAULT_PRESSURE_SENSOR_MIN_BAR,
        DEFAULT_PRESSURE_SENSOR_MAX_BAR,
        DEFAULT_PRESSURE_READ_INTERVAL_MS,
        usare_dati_simulati_per_pressione
    );

    if (pressure_init_status != ESP_OK) {
        ESP_LOGE(TAG, "PRESSURE SENSOR: Impossibile inizializzare il modulo: %s", esp_err_to_name(pressure_init_status));
    } else {
        if (usare_dati_simulati_per_pressione) {
            ESP_LOGI(TAG, "PRESSURE SENSOR: Modulo inizializzato in MODALITA' SIMULAZIONE.");
        } else {
            ESP_LOGI(TAG, "PRESSURE SENSOR: Modulo inizializzato in MODALITA' REALE.");
        }
    }
}





void inizialize_battery_sensor() {
    bool usare_dati_simulati_per_batteria = DEFAULT_BATTERY_SIMULATE_DATA; // Dall'header battery_sensor.h
    // OPPURE: forzare per test
    // usare_dati_simulati_per_batteria = true;

    ESP_LOGI(TAG, "BATTERY SENSOR: Configurazione per dati %s.", usare_dati_simulati_per_batteria ? "SIMULATI" : "REALI");

    // La nuova firma di battery_sensor_init_and_start è:
    // esp_err_t battery_sensor_init_and_start(
    //     adc_channel_t adc_channel,
    //     adc_atten_t atten,
    //     float voltage_divider_factor,
    //     int min_battery_voltage_mv,    // Tensione REALE batteria
    //     int max_battery_voltage_mv,    // Tensione REALE batteria
    //     uint32_t read_interval_ms,
    //     bool simulate_data
    // );
    // Nota: ADC_UNIT e ADC_BITWIDTH sono ora gestiti internamente o presi dai default
    // dentro battery_sensor.c quando si configura adc_reader.

    esp_err_t battery_init_status = battery_sensor_init_and_start(
        DEFAULT_BATTERY_ADC_CHANNEL,            // Canale ADC specifico per la batteria
        DEFAULT_BATTERY_ADC_ATTEN,              // Attenuazione specifica
        DEFAULT_BATTERY_VOLTAGE_DIVIDER_FACTOR,
        DEFAULT_BATTERY_VOLTAGE_MV_MIN,         // Tensione REALE min della batteria
        DEFAULT_BATTERY_VOLTAGE_MV_MAX,         // Tensione REALE max della batteria
        DEFAULT_BATTERY_READ_INTERVAL_MS,
        usare_dati_simulati_per_batteria
    );

    if (battery_init_status != ESP_OK) {
        ESP_LOGE(TAG, "BATTERY SENSOR: Impossibile inizializzare modulo: %s", esp_err_to_name(battery_init_status));
    } else {
        ESP_LOGI(TAG, "BATTERY SENSOR: Modulo inizializzato (Simulato: %s).", usare_dati_simulati_per_batteria ? "SI" : "NO");
    }
}





/**
 * @brief Inizializza il modulo delle valvole bistabili E garantisce la loro chiusura iniziale.
 * Configura i pin GPIO e invia gli impulsi per portare tutte le valvole allo stato chiuso.
 * @return ESP_OK se l'inizializzazione e la sequenza di chiusura iniziale hanno successo.
 * Un codice di errore ESP-IDF altrimenti.
 */
esp_err_t inizialize_bistable_valves(void){ // <-- Ora restituisce esp_err_t come definito in main.h
    esp_err_t ret = ESP_OK; // Variabile per tenere traccia dello stato di errore

    ESP_LOGI(TAG, "Inizializzazione modulo valvole bistabili e chiusura iniziale...");

    // 1. Inizializza i pin GPIO a basso livello (configurazione I/O, stato iniziale driver: coast/sleep)
    ret = bistable_valve_handler_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "CRITICO: Fallita inizializzazione GPIO per handler valvole: %s", esp_err_to_name(ret));
        // Se l'inizializzazione dei GPIO fallisce, non possiamo continuare con gli impulsi.
        // Propaghiamo l'errore.
        return ret;
    }
    ESP_LOGI(TAG, "GPIO handler valvole inizializzati con successo.");

    // 2. Invia impulsi di chiusura a tutte le valvole bistabili per garantire lo stato sicuro al boot.
    // Dobbiamo inviare un impulso di chiusura per *ogni* valvola bistabile.
    ESP_LOGI(TAG, "Invio impulsi di chiusura a ciascuna valvola...");
    for (bistable_valve_id_t valve_id = VALVE_ID_1; valve_id < VALVE_ID_COUNT; valve_id++) {
        // La funzione bistable_valve_pulse gestisce l'attivazione/disattivazione temporanea di nSLEEP e il delay dell'impulso.
        esp_err_t pulse_status = bistable_valve_pulse(valve_id, false); // false = comando CHIUDI
        if (pulse_status != ESP_OK) {
            // QUICHI: Un impulso di chiusura per UNA valvola è fallito.
            // È un errore abbastanza grave da bloccare l'intero boot?
            // Nella maggior parte dei sistemi di sicurezza, sì. Se non puoi garantire che *tutte* le valvole siano chiuse,
            // il sistema potrebbe non essere sicuro per operare.
            ESP_LOGE(TAG, "CRITICO: Fallito impulso di chiusura per valvola ID %d: %s", valve_id, esp_err_to_name(pulse_status));
            // Propaghiamo l'errore del PRIMO impulso che fallisce come stato di fallimento
            // dell'intera sequenza di inizializzazione delle valvole.
            return pulse_status;
             // Se volessi solo loggare un warning e tentare le valvole successive, non fare il 'return' qui,
             // ma dovresti tenere traccia se *almeno una* valvola non si è chiusa.
        }
         // Opzionale: Aggiungi un piccolissimo ritardo tra gli impulsi di valvole diverse se necessario.
         // La bistable_valve_pulse ha già il suo delay interno per la durata dell'impulso.
         // vTaskDelay(pdMS_TO_TICKS(20)); // Esempio: 20ms tra una valvola e l'altra
    }

    // Se il loop finisce senza errori critici, l'inizializzazione delle valvole è considerata riuscita.
    ESP_LOGI(TAG, "Inizializzazione modulo valvole e chiusura iniziale completata con successo.");

    return ESP_OK; // Restituisce ESP_OK se tutto è andato bene.
}






void app_main(void) {

    ESP_LOGI(TAG, "Starting Zigbee device");

    ESP_ERROR_CHECK(nvs_flash_init());

 
    ESP_ERROR_CHECK(gpio_handler_init_buttons()); 

    check_factory_reset();

   
    esp_zb_platform_config_t config = {
        .radio_config = ESP_ZB_DEFAULT_RADIO_CONFIG(),
        .host_config = ESP_ZB_DEFAULT_HOST_CONFIG()
    };
    ESP_ERROR_CHECK(esp_zb_platform_config(&config));

    

    // Inizializza il modulo delle valvole E GARANTISCE LA LORO CHIUSURA AL BOOT.
    // Usiamo ESP_ERROR_CHECK() perché questa è un'inizializzazione critica.
    // Se questa funzione restituisce un errore (perché init_gpio o un impulso di chiusura è fallito),
    // ESP_ERROR_CHECK loggherà l'errore e fermerà l'esecuzione qui.
    ESP_LOGI(TAG, "Chiamata alla funzione di inizializzazione e chiusura valvole.");
    ESP_ERROR_CHECK(inizialize_bistable_valves()); // <--- CONTROLLA LO STATO RITORNATO





    inizialize_flow_sensor();

    inizialize_pressure_sensor(); 

    inizialize_battery_sensor();


    xTaskCreate(esp_zb_task, "Zigbee_main", 8192, NULL, 5, NULL);

    xTaskCreate(battery_update_task, "BatteryTask", 8192, NULL, 4, NULL);

    xTaskCreate(sensor_report_task, "SensorTask", 8192, NULL, 3, NULL);
}

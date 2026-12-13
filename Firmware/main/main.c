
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
#include <math.h>


// Include specifici per Zigbee e ZCL
#include "esp_zigbee_attribute.h"
#include <zb_config_platform.h>
#include "zcl/esp_zigbee_zcl_command.h"
#include "zcl/esp_zigbee_zcl_on_off.h"
#include "zcl/esp_zigbee_zcl_common.h"
#include "zcl/esp_zigbee_zcl_power_config.h"
#include "zcl/esp_zigbee_zcl_pressure_meas.h"
#include "zcl/esp_zigbee_zcl_flow_meas.h"
#include "zdo/esp_zigbee_zdo_common.h"
#include "zdo/esp_zigbee_zdo_command.h"
#include "nwk/esp_zigbee_nwk.h"


static const char *TAG = "MAIN";

// ---------------------------------------------------------------------------------------
// Timing
// ---------------------------------------------------------------------------------------

// How long the reset button must be held at power-on to request a Zigbee factory reset.
#define FACTORY_RESET_HOLD_MS             3000

// Period of the sensor -> ZCL attribute refresh. Runs in the Zigbee task through
// esp_zb_scheduler_alarm(), so it never needs esp_zb_lock_acquire().
#define SENSOR_UPDATE_PERIOD_MS           10000

// Commissioning retry back-off: first retry after 1 s, doubled on every failure up to 60 s,
// so a missing coordinator does not keep the radio scanning continuously.
#define COMMISSIONING_RETRY_FIRST_MS      1000
#define COMMISSIONING_RETRY_MAX_MS        60000

// ---------------------------------------------------------------------------------------
// ZCL value encoding (ZCL spec, Measurement and Sensing clusters)
// ---------------------------------------------------------------------------------------

// Pressure Measurement 0x0403, MeasuredValue (int16): 10 x pressure in kPa.
// 1 bar = 100 kPa -> 1 bar = 1000 units (1 unit = 1 mbar). 0x8000 = invalid/unknown.
#define ZCL_PRESSURE_UNITS_PER_BAR        1000.0f
#define ZCL_PRESSURE_INVALID              ((int16_t)INT16_MIN)
#define ZCL_PRESSURE_MIN                  ((int16_t)(DEFAULT_PRESSURE_SENSOR_MIN_BAR * ZCL_PRESSURE_UNITS_PER_BAR))
#define ZCL_PRESSURE_MAX                  ((int16_t)(DEFAULT_PRESSURE_SENSOR_MAX_BAR * ZCL_PRESSURE_UNITS_PER_BAR))

// Flow Measurement 0x0404, MeasuredValue (uint16): 10 x flow in m3/h.
// 1 L/min = 0.06 m3/h -> 1 L/min = 0.6 units. Resolution is therefore 0.1 m3/h (~1.7 L/min):
// this is a limit of the standard cluster. 0xFFFF = invalid/unknown.
#define ZCL_FLOW_UNITS_PER_L_MIN          0.6f
#define ZCL_FLOW_INVALID                  ((uint16_t)0xFFFF)
#define FLOW_MAX_L_MIN                    60.0f   // upper bound advertised to the coordinator
#define ZCL_FLOW_MIN                      ((uint16_t)0)
#define ZCL_FLOW_MAX                      ((uint16_t)(FLOW_MAX_L_MIN * ZCL_FLOW_UNITS_PER_L_MIN))

// Power Configuration 0x0001, BatteryPercentageRemaining (uint8): 0..200 in 0.5 % steps.
// 0xFF = invalid/unknown (same value as BATTERY_PERCENTAGE_UNKNOWN).
#define ZCL_BATTERY_PERCENT_INVALID       ((uint8_t)0xFF)

// ---------------------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------------------

// Set in app_main() before the Zigbee task starts; read once by esp_zb_task().
static bool s_factory_reset_requested = false;

// The fields below are touched only from the Zigbee task (signal handler, action handler,
// scheduler alarms), so they need no locking.
static bool s_sensor_updates_running = false;
static uint32_t s_commissioning_retry_ms = COMMISSIONING_RETRY_FIRST_MS;

// Last position each valve was successfully driven to. All valves are closed at boot.
// Used to restore the On/Off attribute when a pulse fails.
static bool s_valve_is_open[VALVE_ID_COUNT] = {false};




// Debounced check of the reset button at power-on. Only records the request: the Zigbee
// NVRAM is erased later by esp_zb_task(), because esp_zb_nvram_erase_at_start() only sets a
// RAM flag that esp_zb_start() reads (a restart here would lose it).
static void check_factory_reset(void) {
    if (gpio_handler_factory_reset_held(FACTORY_RESET_HOLD_MS)) {
        ESP_LOGW(TAG, "Factory reset richiesto: la rete Zigbee salvata verrà cancellata all'avvio dello stack");
        s_factory_reset_requested = true;
    }
}




// ---------------------------------------------------------------------------------------
// Sensor value conversion
// ---------------------------------------------------------------------------------------

// Rounds to the nearest unit and clamps to the advertised range. NAN (no valid sample or
// faulty sensor) maps to the ZCL invalid value. A plain float->int cast would truncate and,
// for out-of-range values, is undefined behaviour in C.
static int16_t pressure_bar_to_zcl(float bar) {
    if (isnan(bar)) {
        return ZCL_PRESSURE_INVALID;
    }
    long v = lroundf(bar * ZCL_PRESSURE_UNITS_PER_BAR);
    if (v < ZCL_PRESSURE_MIN) v = ZCL_PRESSURE_MIN;
    if (v > ZCL_PRESSURE_MAX) v = ZCL_PRESSURE_MAX;
    return (int16_t)v;
}

static uint16_t flow_l_min_to_zcl(float l_min) {
    if (isnan(l_min)) {
        return ZCL_FLOW_INVALID;
    }
    long v = lroundf(l_min * ZCL_FLOW_UNITS_PER_L_MIN);
    if (v < ZCL_FLOW_MIN) v = ZCL_FLOW_MIN;
    if (v > ZCL_FLOW_MAX) v = ZCL_FLOW_MAX;
    return (uint16_t)v;
}




static esp_zb_cluster_list_t *create_onoff_cluster(uint8_t endpoint) {
    esp_zb_cluster_list_t *cluster_list = esp_zb_zcl_cluster_list_create();
    esp_zb_on_off_cluster_cfg_t cfg = {.on_off = false};   // valves are closed at boot
    esp_zb_attribute_list_t *attr_list = esp_zb_on_off_cluster_create(&cfg);
    ESP_ERROR_CHECK(esp_zb_cluster_list_add_on_off_cluster(cluster_list, attr_list, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));
    return cluster_list;
}

static esp_zb_cluster_list_t *create_pressure_sensor_cluster(void) {
    esp_zb_cluster_list_t *cluster_list = esp_zb_zcl_cluster_list_create();
    // Start as "invalid" so the coordinator never stores a made-up value during the interview.
    esp_zb_pressure_meas_cluster_cfg_t cfg = {
        .measured_value = ZCL_PRESSURE_INVALID,
        .min_value = ZCL_PRESSURE_MIN,
        .max_value = ZCL_PRESSURE_MAX,
    };
    esp_zb_attribute_list_t *attr_list = esp_zb_pressure_meas_cluster_create(&cfg);
    ESP_ERROR_CHECK(esp_zb_cluster_list_add_pressure_meas_cluster(cluster_list, attr_list, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));
    return cluster_list;
}

static esp_zb_cluster_list_t *create_flow_sensor_cluster(void) {
    esp_zb_cluster_list_t *cluster_list = esp_zb_zcl_cluster_list_create();
    esp_zb_flow_meas_cluster_cfg_t cfg = {
        .measured_value = ZCL_FLOW_INVALID,
        .min_value = ZCL_FLOW_MIN,
        .max_value = ZCL_FLOW_MAX,
    };
    esp_zb_attribute_list_t *attr_list = esp_zb_flow_meas_cluster_create(&cfg);
    ESP_ERROR_CHECK(esp_zb_cluster_list_add_flow_meas_cluster(cluster_list, attr_list, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));
    return cluster_list;
}




// ---------------------------------------------------------------------------------------
// Periodic sensor -> attribute refresh (Zigbee task context only)
// ---------------------------------------------------------------------------------------

// Copies the latest sensor values into the ZCL attributes. Attribute reporting (configured in
// configure_*_reporting) then sends them to the bound coordinator. Must run in the Zigbee task.
static void update_sensor_attributes(void) {
    esp_err_t err;

    // Battery: skip while unknown, so a transient mutex timeout does not overwrite a good value.
    uint8_t battery_zcl = battery_sensor_get_zigbee_percentage();
    if (battery_zcl != ZCL_BATTERY_PERCENT_INVALID) {
        err = esp_zb_zcl_set_attribute_val(HA_ESP_ENDPOINT_GENERAL,
                                           ESP_ZB_ZCL_CLUSTER_ID_POWER_CONFIG,
                                           ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
                                           ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID,
                                           &battery_zcl, false);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Aggiornamento attributo batteria fallito: %s", esp_err_to_name(err));
        }
    }

    // Pressure: an invalid value is written on purpose, so a faulty sensor becomes visible.
    float pressure_bar = pressure_sensor_get_pressure_bar();
    int16_t pressure_zcl = pressure_bar_to_zcl(pressure_bar);
    err = esp_zb_zcl_set_attribute_val(HA_ESP_SENSOR_PRESSURE_ENDPOINT,
                                       ESP_ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT,
                                       ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
                                       ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_VALUE_ID,
                                       &pressure_zcl, false);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Aggiornamento attributo pressione fallito: %s", esp_err_to_name(err));
    }

    float flow_l_min = flow_sensor_get_flow_rate_L_per_min();
    uint16_t flow_zcl = flow_l_min_to_zcl(flow_l_min);
    err = esp_zb_zcl_set_attribute_val(HA_ESP_SENSOR_FLOW_ENDPOINT,
                                       ESP_ZB_ZCL_CLUSTER_ID_FLOW_MEASUREMENT,
                                       ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
                                       ESP_ZB_ZCL_ATTR_FLOW_MEASUREMENT_VALUE_ID,
                                       &flow_zcl, false);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Aggiornamento attributo flusso fallito: %s", esp_err_to_name(err));
    }

    ESP_LOGI(TAG, "Sensor Report - Pressure: %.3f bar (ZCL %d), Flow: %.2f L/min (ZCL %u), Battery: ZCL %u",
             pressure_bar, pressure_zcl, flow_l_min, flow_zcl, battery_zcl);
}

// Scheduler alarm callback: refreshes the attributes and re-arms itself.
static void sensor_update_alarm_cb(uint8_t param) {
    (void)param;
    if (!s_sensor_updates_running) {
        return;
    }
    update_sensor_attributes();
    esp_zb_scheduler_alarm(sensor_update_alarm_cb, 0, SENSOR_UPDATE_PERIOD_MS);
}

static void start_sensor_updates(void) {
    if (s_sensor_updates_running) {
        return;   // already armed (e.g. rejoin after a parent change)
    }
    s_sensor_updates_running = true;
    sensor_update_alarm_cb(0);   // first refresh now, then every SENSOR_UPDATE_PERIOD_MS
}

static void stop_sensor_updates(void) {
    s_sensor_updates_running = false;
    esp_zb_scheduler_alarm_cancel(sensor_update_alarm_cb, 0);
}




// ---------------------------------------------------------------------------------------
// Attribute reporting defaults
// ---------------------------------------------------------------------------------------
// Applied only on the first join: the values are then kept in NVRAM, and a Configure
// Reporting sent later by the coordinator must not be overwritten at every reboot.
// Note: .direction takes esp_zb_zcl_report_direction_t (SEND = 0), not the command direction
// enum; ESP_ZB_ZCL_CMD_DIRECTION_TO_CLI (1) would mean "report to be received".
// Reports go to the devices bound to these clusters (Zigbee2MQTT/ZHA bind and send their own
// Configure Reporting during the interview, which overrides these defaults). The dst fields
// below do not select the destination.

static void update_reporting_info(esp_zb_zcl_reporting_info_t *info, const char *name) {
    esp_err_t err = esp_zb_zcl_update_reporting_info(info);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Configurazione reporting %s fallita: %s", name, esp_err_to_name(err));
    }
}

static void configure_sensor_reporting(void) {

    esp_zb_zcl_reporting_info_t pressure_reporting = {
        .direction = ESP_ZB_ZCL_REPORT_DIRECTION_SEND,   // this device sends the reports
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
            .delta.u16 = 10     // 10 units = 1 kPa = 10 mbar
        }
    };
    update_reporting_info(&pressure_reporting, "pressione");

    esp_zb_zcl_reporting_info_t flow_reporting = {
        .direction = ESP_ZB_ZCL_REPORT_DIRECTION_SEND,   // this device sends the reports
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
            .delta.u16 = 1       // 1 unit = 0.1 m3/h, the cluster resolution
        }
    };
    update_reporting_info(&flow_reporting, "flusso");
}

static void configure_battery_reporting(void) {
    esp_zb_zcl_reporting_info_t battery_reporting_info = {
        .direction = ESP_ZB_ZCL_REPORT_DIRECTION_SEND,   // this device sends the reports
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
            .delta.u8 = 2        // 2 units = 1 %
        }
    };
    update_reporting_info(&battery_reporting_info, "batteria");
}




// ---------------------------------------------------------------------------------------
// On/Off -> valves
// ---------------------------------------------------------------------------------------

// Scheduler callback that writes back the real valve position after a failed pulse.
// param = endpoint. The position is read here, not captured when scheduling, so a command
// that succeeds in the meantime is not undone.
static void onoff_restore_cb(uint8_t param) {
    uint8_t endpoint = param;
    if (endpoint < HA_ESP_ENDPOINT_RELAY1 || endpoint > HA_ESP_ENDPOINT_RELAY5) {
        return;
    }
    // Endpoints RELAY1..RELAY5 are consecutive and map to VALVE_ID_1..VALVE_ID_5.
    bool value = s_valve_is_open[VALVE_ID_1 + (endpoint - HA_ESP_ENDPOINT_RELAY1)];
    esp_err_t err = esp_zb_zcl_set_attribute_val(endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
                                                 ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
                                                 ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID, &value, false);
    ESP_LOGW(TAG, "Endpoint %u: attributo On/Off riportato a %s (stato reale della valvola) - %s",
             endpoint, value ? "ON" : "OFF", esp_err_to_name(err));
}

static esp_err_t zb_attribute_handler(const esp_zb_zcl_set_attr_value_message_t *message) {
    bool desired_on_state = false;

    ESP_RETURN_ON_FALSE(message, ESP_FAIL, TAG, "Messaggio attributo nullo");
    ESP_RETURN_ON_FALSE(message->info.status == ESP_ZB_ZCL_STATUS_SUCCESS, ESP_ERR_INVALID_ARG, TAG, "Messaggio attributo con stato errore: %d", message->info.status);

    ESP_LOGI(TAG, "Ricevuto comando Set Attribute: endpoint(ep%d), cluster(0x%04X), attribute(0x%04X), type(0x%02X)",
             message->info.dst_endpoint,
             message->info.cluster,
             message->attribute.id,
             message->attribute.data.type);

    if (message->info.cluster != ESP_ZB_ZCL_CLUSTER_ID_ON_OFF ||
        message->attribute.id != ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID ||
        message->attribute.data.type != ESP_ZB_ZCL_ATTR_TYPE_BOOL) {
        ESP_LOGD(TAG, "Messaggio attributo non per cluster On/Off o attributo OnOff.");
        return ESP_OK;
    }

    if (message->attribute.data.value == NULL) {
        ESP_LOGW(TAG, "Valore attributo On/Off nullo nel messaggio.");
        return ESP_ERR_INVALID_ARG;
    }
    desired_on_state = *(bool *)message->attribute.data.value;

    ESP_LOGI(TAG, "Comando On/Off per endpoint %d: %s",
             message->info.dst_endpoint, desired_on_state ? "ON (APRI)" : "OFF (CHIUDI)");

    // Endpoints HA_ESP_ENDPOINT_RELAY1..5 map 1:1 to VALVE_ID_1..5 (ON = open, OFF = close).
    bistable_valve_id_t valve_to_control = VALVE_ID_COUNT;
    switch (message->info.dst_endpoint) {
        case HA_ESP_ENDPOINT_RELAY1: valve_to_control = VALVE_ID_1; break;
        case HA_ESP_ENDPOINT_RELAY2: valve_to_control = VALVE_ID_2; break;
        case HA_ESP_ENDPOINT_RELAY3: valve_to_control = VALVE_ID_3; break;
        case HA_ESP_ENDPOINT_RELAY4: valve_to_control = VALVE_ID_4; break;
        case HA_ESP_ENDPOINT_RELAY5: valve_to_control = VALVE_ID_5; break;
        default:
            ESP_LOGW(TAG, "Endpoint %d non corrisponde a una valvola bistabile conosciuta.", message->info.dst_endpoint);
            return ESP_ERR_NOT_FOUND;
    }

    // Low battery: refuse to OPEN (a valve opened now might not be closable later), but always
    // CLOSE. An unknown voltage (NAN, no sample yet) does not block the command.
    esp_err_t pulse_ret;
    float battery_v = battery_sensor_get_voltage_V();
    if (desired_on_state && !isnan(battery_v) && battery_v < VALVE_OPEN_MIN_BATTERY_V) {
        ESP_LOGW(TAG, "Batteria bassa (%.2f V < %.2f V): apertura valvola %d rifiutata.",
                 battery_v, VALVE_OPEN_MIN_BATTERY_V, valve_to_control);
        pulse_ret = ESP_ERR_INVALID_STATE;
    } else {
        // Blocks the Zigbee task for one pulse (~VALVE_PULSE_DURATION_MS + 12 ms). Acceptable for a
        // single command; move pulses to a dedicated valve task if longer sequences are added.
        pulse_ret = bistable_valve_pulse(valve_to_control, desired_on_state);
    }
    if (pulse_ret != ESP_OK) {
        ESP_LOGE(TAG, "Errore durante l'invio dell'impulso alla valvola %d: %s", valve_to_control, esp_err_to_name(pulse_ret));
        // The stack has already stored the requested value. Write the real valve position back
        // shortly after this callback returns (writing it from inside the callback could be
        // overwritten by the stack), so the coordinator sees that the command did not happen.
        esp_zb_scheduler_alarm(onoff_restore_cb, message->info.dst_endpoint, 10);
        return pulse_ret;
    }

    s_valve_is_open[valve_to_control] = desired_on_state;
    return ESP_OK;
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

        case ESP_ZB_CORE_CMD_DEFAULT_RESP_CB_ID: {
            if (message == NULL) {
                ESP_LOGE(TAG, "Messaggio per Default Response è NULL");
                break;
            }
            const esp_zb_zcl_cmd_default_resp_message_t *default_rsp_msg = (const esp_zb_zcl_cmd_default_resp_message_t *)message;

            ESP_LOGI(TAG, "Ricevuta Default Response:");
            ESP_LOGI(TAG, "  src_endpoint: %d", default_rsp_msg->info.src_endpoint);
            ESP_LOGI(TAG, "  dst_endpoint: %d", default_rsp_msg->info.dst_endpoint);
            ESP_LOGI(TAG, "  cluster: 0x%04x", default_rsp_msg->info.cluster);
            ESP_LOGI(TAG, "  profile: 0x%04x", default_rsp_msg->info.profile);
            ESP_LOGI(TAG, "  status_code: 0x%02x", default_rsp_msg->status_code);
            ESP_LOGI(TAG, "  resp_to_cmd: 0x%02x", default_rsp_msg->resp_to_cmd);

            if (default_rsp_msg->status_code == ESP_ZB_ZCL_STATUS_SUCCESS) {
                ESP_LOGI(TAG, "Il comando precedente è stato eseguito con successo.");
            } else {
                ESP_LOGW(TAG, "Il comando precedente ha fallito con stato: 0x%02x", default_rsp_msg->status_code);
            }
            break;
        }

        default:
            ESP_LOGW(TAG, "Unhandled Zigbee action(0x%x)", callback_id);
            break;
    }

    return ret;
}




// ---------------------------------------------------------------------------------------
// Commissioning (BDB) and network state
// ---------------------------------------------------------------------------------------

// Scheduler callback used to (re)start commissioning after a delay. param = BDB mode mask.
static void schedule_commissioning_retry(uint8_t mode_mask);

// Starts commissioning now. If the stack refuses (e.g. busy), no signal will follow, so the
// attempt is rescheduled instead of leaving the device off-network until the next reboot.
static void bdb_start_commissioning_cb(uint8_t mode_mask) {
    esp_err_t err = esp_zb_bdb_start_top_level_commissioning(mode_mask);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Avvio commissioning (mode 0x%02x) fallito: %s", mode_mask, esp_err_to_name(err));
        schedule_commissioning_retry(mode_mask);
    }
}

// Retries commissioning after the current back-off delay, then doubles the delay.
static void schedule_commissioning_retry(uint8_t mode_mask) {
    ESP_LOGW(TAG, "Nuovo tentativo di commissioning (mode 0x%02x) tra %" PRIu32 " ms", mode_mask, s_commissioning_retry_ms);
    esp_zb_scheduler_alarm(bdb_start_commissioning_cb, mode_mask, s_commissioning_retry_ms);
    s_commissioning_retry_ms *= 2;
    if (s_commissioning_retry_ms > COMMISSIONING_RETRY_MAX_MS) {
        s_commissioning_retry_ms = COMMISSIONING_RETRY_MAX_MS;
    }
}

// Sends the current On/Off value of every valve endpoint to the bound coordinator.
// After a reboot the valves have been closed and the attributes start from OFF, but the stack
// reports only on change, so without this the coordinator could keep showing an old ON state.
static void report_all_valve_states(void) {
    for (uint8_t ep = HA_ESP_ENDPOINT_RELAY1; ep <= HA_ESP_ENDPOINT_RELAY5; ep++) {
        esp_zb_zcl_report_attr_cmd_t report = {
            .zcl_basic_cmd.src_endpoint = ep,
            .address_mode = ESP_ZB_APS_ADDR_MODE_DST_ADDR_ENDP_NOT_PRESENT,   // send to bindings
            .clusterID = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
            .direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_CLI,
            .attributeID = ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID,
        };
        esp_err_t err = esp_zb_zcl_report_attr_cmd_req(&report);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Report On/Off endpoint %u fallito: %s", ep, esp_err_to_name(err));
        }
    }
}

// Called once the device is on a network: after a successful steering, and after a reboot
// when the network saved in NVRAM has been restored (no steering signal in that case).
// first_join: true only after steering, when the default reporting configuration is applied.
static void on_network_ready(bool first_join) {
    s_commissioning_retry_ms = COMMISSIONING_RETRY_FIRST_MS;
    ESP_LOGI(TAG, "In rete: PAN ID 0x%04hx, canale %d, short address 0x%04hx",
             esp_zb_get_pan_id(), esp_zb_get_current_channel(), esp_zb_get_short_address());
    if (first_join) {
        configure_battery_reporting();
        configure_sensor_reporting();
    }
    report_all_valve_states();
    start_sensor_updates();
}

void esp_zb_app_signal_handler(esp_zb_app_signal_t *signal_struct) {
    uint32_t *p_sg_p = signal_struct->p_app_signal;
    esp_err_t status = signal_struct->esp_err_status;
    esp_zb_app_signal_type_t sig_type = (esp_zb_app_signal_type_t)*p_sg_p;

    switch (sig_type) {
        case ESP_ZB_ZDO_SIGNAL_SKIP_STARTUP:
            // Stack is up: BDB initialization restores a saved network (if any) and then emits
            // DEVICE_FIRST_START or DEVICE_REBOOT.
            ESP_LOGI(TAG, "Stack Zigbee inizializzato, avvio BDB initialization");
            bdb_start_commissioning_cb(ESP_ZB_BDB_MODE_INITIALIZATION);
            break;

        case ESP_ZB_BDB_SIGNAL_DEVICE_FIRST_START:
        case ESP_ZB_BDB_SIGNAL_DEVICE_REBOOT:
            if (status != ESP_OK) {
                ESP_LOGW(TAG, "BDB initialization fallita: %s", esp_err_to_name(status));
                schedule_commissioning_retry(ESP_ZB_BDB_MODE_INITIALIZATION);
            } else if (esp_zb_bdb_is_factory_new()) {
                // No saved network: join one.
                ESP_LOGI(TAG, "Dispositivo nuovo: avvio network steering");
                bdb_start_commissioning_cb(ESP_ZB_BDB_MODE_NETWORK_STEERING);
            } else {
                // Saved network restored from NVRAM: no steering needed.
                ESP_LOGI(TAG, "Riavvio con rete salvata");
                on_network_ready(false);
            }
            break;

        case ESP_ZB_BDB_SIGNAL_STEERING:
            if (status == ESP_OK) {
                ESP_LOGI(TAG, "Network steering successful!");
                on_network_ready(true);
            } else {
                ESP_LOGW(TAG, "Network steering fallito: %s", esp_err_to_name(status));
                schedule_commissioning_retry(ESP_ZB_BDB_MODE_NETWORK_STEERING);
            }
            break;

        case ESP_ZB_ZDO_SIGNAL_LEAVE: {
            const esp_zb_zdo_signal_leave_params_t *leave_params =
                (const esp_zb_zdo_signal_leave_params_t *)esp_zb_app_signal_get_params(p_sg_p);
            if (status != ESP_OK) {
                ESP_LOGW(TAG, "Segnale LEAVE con errore: %s", esp_err_to_name(status));
            } else if (leave_params && leave_params->leave_type == ESP_ZB_NWK_LEAVE_TYPE_RESET) {
                stop_sensor_updates();
                // Removed from the network without rejoin (e.g. deleted in Zigbee2MQTT/ZHA):
                // erase the saved network and restart, so the device can be paired again.
                // Valves are closed again at the next boot.
                ESP_LOGW(TAG, "Rimosso dalla rete (leave senza rejoin): factory reset Zigbee e riavvio");
                esp_zb_factory_reset();
            } else {
                // Leave with rejoin: the stack rejoins by itself. The attribute refresh keeps
                // running (writing attributes while off-network is harmless), because the
                // signal emitted after a successful rejoin is not guaranteed to be one that
                // calls on_network_ready().
                ESP_LOGW(TAG, "Leave con rejoin: attendo il rientro in rete");
            }
            break;
        }

        default:
            ESP_LOGI(TAG, "Zigbee signal: 0x%" PRIx32 " (%s), status: %s",
                     *p_sg_p, esp_zb_zdo_signal_to_string(sig_type), esp_err_to_name(status));
            break;
    }
}




// Writes `str` into a ZCL character string buffer: byte 0 = length, then the characters
// (no terminator). Truncates if the string does not fit.
static void zcl_set_string(uint8_t *buf, size_t buf_size, const char *str) {
    size_t len = strlen(str);
    if (len > buf_size - 1) {
        len = buf_size - 1;
    }
    if (len > 0xFE) {
        len = 0xFE;   // 0xFF is the ZCL "invalid string" length
    }
    buf[0] = (uint8_t)len;
    memcpy(&buf[1], str, len);
}

static esp_zb_attribute_list_t *create_basic_cluster(void) {

    esp_zb_basic_cluster_cfg_t basic_cluster_cfg = {
        .zcl_version = ESP_ZB_ZCL_BASIC_ZCL_VERSION_DEFAULT_VALUE,
        .power_source = 0x03  // Battery (0x03 = battery, 0x01 = mains, 0x04 = DC)
    };

    static uint32_t ApplicationVersion = 0x0002;
    static uint32_t StackVersion = 0x0004;
    static uint32_t HWVersion = 0x0003;

    // ZCL strings (byte 0 = length). Static: they must outlive this function until
    // esp_zb_device_register() has copied the data model.
    static uint8_t ManufacturerName[32];
    static uint8_t ModelIdentifier[32];
    static uint8_t DateCode[16];
    static uint8_t BuildID[16];
    zcl_set_string(ManufacturerName, sizeof(ManufacturerName), "Mirko Ugolini");
    zcl_set_string(ModelIdentifier, sizeof(ModelIdentifier), "Water Dispenser");
    zcl_set_string(DateCode, sizeof(DateCode), "20250507");
    zcl_set_string(BuildID, sizeof(BuildID), "01.01.01.test");

    esp_zb_attribute_list_t *basic_cluster = esp_zb_basic_cluster_create(&basic_cluster_cfg);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_APPLICATION_VERSION_ID, &ApplicationVersion);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_STACK_VERSION_ID, &StackVersion);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_HW_VERSION_ID, &HWVersion);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_MANUFACTURER_NAME_ID, ManufacturerName);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID, ModelIdentifier);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_DATE_CODE_ID, DateCode);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_SW_BUILD_ID, BuildID);

    return basic_cluster;
}



static esp_zb_attribute_list_t *create_power_cluster(void) {
    esp_zb_power_config_cluster_cfg_t power_cfg = {0};
    esp_zb_attribute_list_t *power_attr = esp_zb_power_config_cluster_create(&power_cfg);

    // Unknown until the first battery sample; the stack copies the value.
    uint8_t initial_zigbee_battery_val = ZCL_BATTERY_PERCENT_INVALID;
    esp_zb_power_config_cluster_add_attr(
        power_attr,
        ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID,
        &initial_zigbee_battery_val
    );
    return power_attr;
}




static void esp_zb_task(void *pvParameters) {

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
    ESP_ERROR_CHECK(esp_zb_ep_list_add_ep(ep_list, general_cluster_list, general_config));

    for (uint8_t ep = HA_ESP_ENDPOINT_RELAY1; ep <= HA_ESP_ENDPOINT_RELAY5; ep++) {
        esp_zb_endpoint_config_t relay_config = {
            .endpoint = ep,
            .app_profile_id = ESP_ZB_AF_HA_PROFILE_ID,
            .app_device_id = ESP_ZB_HA_ON_OFF_OUTPUT_DEVICE_ID,
            .app_device_version = 0
        };
        ESP_ERROR_CHECK(esp_zb_ep_list_add_ep(ep_list, create_onoff_cluster(ep), relay_config));
    }

    esp_zb_endpoint_config_t pressure_config = {
        .endpoint = HA_ESP_SENSOR_PRESSURE_ENDPOINT,
        .app_profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .app_device_id = ESP_ZB_HA_SIMPLE_SENSOR_DEVICE_ID,
        .app_device_version = 0
    };
    ESP_ERROR_CHECK(esp_zb_ep_list_add_ep(ep_list, create_pressure_sensor_cluster(), pressure_config));

    esp_zb_endpoint_config_t flow_config = {
        .endpoint = HA_ESP_SENSOR_FLOW_ENDPOINT,
        .app_profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .app_device_id = ESP_ZB_HA_SIMPLE_SENSOR_DEVICE_ID,
        .app_device_version = 0
    };
    ESP_ERROR_CHECK(esp_zb_ep_list_add_ep(ep_list, create_flow_sensor_cluster(), flow_config));

    ESP_ERROR_CHECK(esp_zb_device_register(ep_list));

    esp_zb_core_action_handler_register(zb_action_handler);

    ESP_ERROR_CHECK(esp_zb_set_primary_network_channel_set(ESP_ZB_PRIMARY_CHANNEL_MASK));

    // Factory reset requested with the button at power-on: the flag is consumed by
    // esp_zb_start() below, which erases zb_storage before restoring any network.
    if (s_factory_reset_requested) {
        ESP_LOGW(TAG, "Cancellazione NVRAM Zigbee (factory reset)");
        esp_zb_nvram_erase_at_start(true);
    }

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
 *
 * A CLOSE pulse is sent to every valve, even if an earlier one fails, so that a single bad
 * channel cannot leave the other valves open. Returns the first error, or ESP_OK.
 */
esp_err_t inizialize_bistable_valves(void) {
    ESP_LOGI(TAG, "Inizializzazione modulo valvole bistabili e chiusura iniziale...");

    esp_err_t ret = bistable_valve_handler_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "CRITICO: Fallita inizializzazione GPIO per handler valvole: %s", esp_err_to_name(ret));
        return ret;
    }

    esp_err_t first_error = ESP_OK;
    for (bistable_valve_id_t valve_id = VALVE_ID_1; valve_id < VALVE_ID_COUNT; valve_id++) {
        esp_err_t pulse_status = bistable_valve_pulse(valve_id, false); // false = CLOSE
        if (pulse_status == ESP_OK) {
            s_valve_is_open[valve_id] = false;
        } else {
            ESP_LOGE(TAG, "CRITICO: Fallito impulso di chiusura per valvola ID %d: %s", valve_id, esp_err_to_name(pulse_status));
            if (first_error == ESP_OK) {
                first_error = pulse_status;
            }
        }
    }

    if (first_error == ESP_OK) {
        ESP_LOGI(TAG, "Chiusura iniziale di tutte le valvole completata.");
    }
    return first_error;
}




// NVS is required by the Zigbee stack. A full or outdated partition is erased and
// re-initialized (standard ESP-IDF pattern) instead of aborting into a reboot loop.
static esp_err_t init_nvs(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "Partizione NVS piena o di versione diversa: cancellazione e reinizializzazione");
        ESP_RETURN_ON_ERROR(nvs_flash_erase(), TAG, "nvs_flash_erase fallita");
        ret = nvs_flash_init();
    }
    return ret;
}




void app_main(void) {

    ESP_LOGI(TAG, "Starting Zigbee device");

    // 1. Safety first: close every valve before anything that can block, abort or restart
    //    (NVS, factory reset button, Zigbee). A latching valve keeps its last position across
    //    resets, so a reboot loop before this point would leave open valves open.
    //    No abort on failure: a reboot loop would be worse than running with one bad channel.
    esp_err_t valves_status = inizialize_bistable_valves();
    if (valves_status != ESP_OK) {
        ESP_LOGE(TAG, "CRITICO: chiusura iniziale delle valvole non completa (%s). Si prosegue.",
                 esp_err_to_name(valves_status));
    }

    // 2. NVS (required by the Zigbee stack).
    ESP_ERROR_CHECK(init_nvs());

    // 3. Factory reset button (debounced long press). Not fatal if the GPIO cannot be set up.
    if (gpio_handler_init_buttons() == ESP_OK) {
        check_factory_reset();
    } else {
        ESP_LOGE(TAG, "Pulsante di reset non disponibile: controllo factory reset saltato");
    }

    esp_zb_platform_config_t config = {
        .radio_config = ESP_ZB_DEFAULT_RADIO_CONFIG(),
        .host_config = ESP_ZB_DEFAULT_HOST_CONFIG()
    };
    ESP_ERROR_CHECK(esp_zb_platform_config(&config));

    // 4. Sensors. Failures are logged by each helper; the matching attribute then stays
    //    "invalid" on the coordinator.
    inizialize_flow_sensor();
    inizialize_pressure_sensor();
    inizialize_battery_sensor();

    // 5. Zigbee. Sensor attributes are refreshed from inside the Zigbee task once the device
    //    is on a network (see on_network_ready), so no extra reporting tasks are needed.
    BaseType_t zb_task_ok = xTaskCreate(esp_zb_task, "Zigbee_main", 8192, NULL, 5, NULL);
    if (zb_task_ok != pdPASS) {
        ESP_LOGE(TAG, "Impossibile creare il task Zigbee: riavvio");
        esp_restart();
    }
}

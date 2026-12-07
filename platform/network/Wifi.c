#include "Wifi.h"
#include "ByteAccess.h"
#include "Memory.h"
#include "cy_network_mw_core.h"
#include "cy_wcm.h"
#include "whd_wifi_api.h"
#include "whd_wlioctl.h"

#include <stdatomic.h>
#include <string.h>

int wifi_board_initialize(void);
enum
{
    HotspotChannel = 6,
    StationListCapacity = 10
};
/* A single network worker owns this state. The radio callback only sets the atomic flag. */
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
static int initialization_attempted;
static int initialization_result;
static atomic_bool stations_changed;
static int station_count;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

static void radio_event(cy_wcm_event_t event, cy_wcm_event_data_t* data)
{
    (void)data;
    if (event == CY_WCM_EVENT_STA_JOINED_SOFTAP || event == CY_WCM_EVENT_STA_LEFT_SOFTAP) {
        atomic_store(&stations_changed, true);
    }
}

/* The pinned WIFI5 driver initializes WPA2-AES SoftAP with a mixed WPA1/WPA2
 * authentication mask. Restrict the BSS before its first beacon. */
whd_result_t wifi_start_wpa2_bss(whd_interface_t interface)
{
    whd_result_t result = whd_wifi_set_ioctl_value(interface, WLC_SET_WPA_AUTH, WPA2_AUTH_PSK);
    if (result != WHD_SUCCESS) {
        return result;
    }
    return whd_wifi_start_ap(interface);
}

int wifi_initialize(void)
{
    /* The network owner calls this from one worker. Never clear live pools on
     * a later start/restart request, including after a partial SDK failure. */
    if (initialization_attempted) {
        return initialization_result;
    }
    initialization_attempted = 1;
    initialization_result = -4;
    /* NOLOAD network statics are owned here, not cleared after workers start. */
    // The linker supplies the section boundaries.
    // NOLINTBEGIN(bugprone-reserved-identifier,cppcoreguidelines-avoid-non-const-global-variables)
    extern unsigned char __network_sdram_start[];
    extern const unsigned char __network_sdram_end[];
    // NOLINTEND(bugprone-reserved-identifier,cppcoreguidelines-avoid-non-const-global-variables)
    network_memset(
      __network_sdram_start, 0, (uintptr_t)__network_sdram_end - (uintptr_t)__network_sdram_start);
    if (!network_memory_initialize()) {
        return initialization_result;
    }
    int status = wifi_board_initialize();
    if (status) {
        return initialization_result = status;
    }
    cy_wcm_config_t config = { .interface = CY_WCM_INTERFACE_TYPE_AP };
    status = (int)cy_wcm_init(&config);
    if (!status) {
        status = (int)cy_wcm_register_event_callback(radio_event);
    }
    return initialization_result = status;
}

int wifi_start_ap(const char* ssid, const char* password)
{
    if (!ssid || !password) {
        return -1;
    }
    const size_t ssid_length = strnlen(ssid, CY_WCM_MAX_SSID_LEN + 1);
    const size_t key_length = strnlen(password, CY_WCM_MAX_PASSPHRASE_LEN + 1);
    if (!ssid_length || ssid_length > CY_WCM_MAX_SSID_LEN || key_length < CY_WCM_MIN_PASSPHRASE_LEN ||
        key_length > CY_WCM_MAX_PASSPHRASE_LEN) {
        return -1;
    }
    for (size_t i = 0; i < key_length; ++i) {
        if ((unsigned char)password[i] < ' ' || (unsigned char)password[i] > '~') {
            return -1;
        }
    }
    cy_wcm_ap_config_t config = { .band = CY_WCM_WIFI_BAND_2_4GHZ, .channel = HotspotChannel };
    int result = (int)cy_wcm_set_ap_ip_setting(
      &config.ip_settings, "192.168.4.1", "255.255.255.0", "192.168.4.1", CY_WCM_IP_VER_V4);
    if (result) {
        return result;
    }
    network_memcpy(config.ap_credentials.SSID, ssid, ssid_length);
    network_memcpy(config.ap_credentials.password, password, key_length);
    config.ap_credentials.security = CY_WCM_SECURITY_WPA2_AES_PSK;
    result = (int)cy_wcm_start_ap(&config);
    station_count = 0;
    atomic_store(&stations_changed, true);
    volatile unsigned char* secret = config.ap_credentials.password;
    for (size_t i = 0; i < sizeof(config.ap_credentials.password); ++i) {
        secret[i] = 0;
    }
    return result;
}

int wifi_stop_ap(void) { return (int)cy_wcm_stop_ap(); }

int wifi_ap_clients(void)
{
    if (!atomic_exchange(&stations_changed, false)) {
        return station_count;
    }
    cy_wcm_mac_t clients[StationListCapacity] = { 0 };
    if (cy_wcm_get_associated_client_list(clients, StationListCapacity) != CY_RSLT_SUCCESS) {
        atomic_store(&stations_changed, true);
        return -1;
    }
    const cy_wcm_mac_t empty = { 0 };
    int count = 0;
    while (count < StationListCapacity && memcmp(clients[count], empty, sizeof(empty)) != 0) {
        ++count;
    }
    station_count = count;
    return station_count;
}

NX_IP* wifi_ip(void) { return cy_network_get_nw_interface(CY_NETWORK_WIFI_AP_INTERFACE, 0); }
NX_PACKET_POOL* wifi_packet_pool(void)
{
    NX_IP* ip = wifi_ip();
    return ip ? ip->nx_ip_default_packet_pool : NULL;
}

NX_PACKET_POOL* wifi_receive_pool(void)
{
    void* pool = NULL;
    if (cy_network_get_packet_pool(CY_NETWORK_PACKET_RX, &pool) != CY_RSLT_SUCCESS) {
        return NULL;
    }
    return pool;
}

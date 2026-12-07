#ifndef PROTOMATE_WIFI_H
#define PROTOMATE_WIFI_H
#include "nx_api.h"
#ifdef __cplusplus
extern "C" {
#endif
int wifi_initialize(void);
uint32_t wifi_board_id(void);
int wifi_start_ap(const char* ssid, const char* password);
int wifi_stop_ap(void);
int wifi_ap_clients(void);
NX_IP* wifi_ip(void);
NX_PACKET_POOL* wifi_packet_pool(void);
NX_PACKET_POOL* wifi_receive_pool(void);
#ifdef __cplusplus
}
#endif
#endif

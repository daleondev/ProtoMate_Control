#ifndef PROTOMATE_NX_USER_H
#define PROTOMATE_NX_USER_H
/* NetX tests these settings with preprocessor conditionals in its public headers. */
// NOLINTBEGIN(cppcoreguidelines-macro-to-enum,modernize-macro-to-enum,cppcoreguidelines-macro-usage)
#define NX_DISABLE_IPV6
/* Cortex-M7 nx_port.h otherwise selects its legacy 100 Hz default before
 * nx_api.h can derive this from our 1 kHz ThreadX clock. */
#define NX_IP_PERIODIC_RATE TX_TIMER_TICKS_PER_SECOND
#define NX_ENABLE_DUAL_PACKET_POOL
#define NX_PACKET_ALIGNMENT 32
#define NX_PHYSICAL_HEADER 64
#define NX_DHCP_CLIENT_USER_CREATE_PACKET_POOL
#define NX_DNS_CLIENT_USER_CREATE_PACKET_POOL
#define NX_DHCP_THREAD_STACK_SIZE 2048
#define NX_DHCP_THREAD_PRIORITY 11
#define NX_DHCP_IP_ADDRESS_MAX_LIST_SIZE 10
#define NX_DHCP_CLIENT_RECORD_TABLE_SIZE 10
/* NetX counts each code in the client's parameter request list against this
 * limit before parsing later options such as the requested IP and server ID.
 * The tested NetworkManager client needed more than the default 12 entries. */
#define NX_DHCP_CLIENT_OPTIONS_MAX 32
#define NX_ENABLE_EXTENDED_NOTIFY_SUPPORT
// NOLINTEND(cppcoreguidelines-macro-to-enum,modernize-macro-to-enum,cppcoreguidelines-macro-usage)
#endif

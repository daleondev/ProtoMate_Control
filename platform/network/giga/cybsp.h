#ifndef PROTOMATE_WIFI_CYBSP_H
#define PROTOMATE_WIFI_CYBSP_H
#include "stm32_cyhal_gpio_pin.h"
#include "stm32h7xx_hal.h"
/* The Infineon PAL tests these board configuration macros in #if expressions. */
// NOLINTBEGIN(cppcoreguidelines-macro-to-enum,modernize-macro-to-enum)
#define CYBSP_SDIO_INTERFACE 1
#define CYBSP_SPI_INTERFACE 2
#define CYBSP_USB_INTERFACE 3
#define CYBSP_M2M_INTERFACE 4
#define CYBSP_WIFI_INTERFACE_TYPE CYBSP_SDIO_INTERFACE
#define CYBSP_WIFI_SDIO_CMD PD2
#define CYBSP_WIFI_SDIO_CLK PC12
#define CYBSP_WIFI_SDIO_D0 PC8
#define CYBSP_WIFI_SDIO_D1 PC9
#define CYBSP_WIFI_SDIO_D2 PC10
#define CYBSP_WIFI_SDIO_D3 PC11
#define CYBSP_WIFI_WL_REG_ON PB10
#define CYBSP_WIFI_WL_HOSTWAKE PI8
#define CYBSP_WIFI_HOST_WAKE PI8
#define CYBSP_WIFI_HOST_WAKE_IRQ_EVENT CYHAL_GPIO_IRQ_RISE
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming) -- required PAL name
#define _CYHAL_SDIO_DMA_BUFFER_SIZE 512
#define CYHAL_ISR_PRIORITY_DEFAULT 5
// NOLINTEND(cppcoreguidelines-macro-to-enum,modernize-macro-to-enum)
#endif

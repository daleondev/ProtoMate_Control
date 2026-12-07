#include "ByteAccess.h"
#include "cybsp.h"
#include "stm32_cyhal_sdio_ex.h"
#include "tx_api.h"
#include <limits.h>

/* WHD exports the active NVRAM resource. Its replacement must outlive the radio. */
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
extern uint32_t dynamic_nvram_size;
extern const void* dynamic_nvram_image;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)
// ThreadX interrupt accounting ABI.
// NOLINTBEGIN(bugprone-reserved-identifier)
void _tx_execution_isr_enter(void);
void _tx_execution_isr_exit(void);
// NOLINTEND(bugprone-reserved-identifier)

uint32_t wifi_board_id(void) { return HAL_GetUIDw0() ^ HAL_GetUIDw1() ^ HAL_GetUIDw2(); }

static int prepare_nvram(void)
{
    enum
    {
        NvramCapacity = 2048,
        NibbleBits = 4,
        HexMask = 15
    };
    static __attribute__((section(".network_sdram.nvram"))) char nvram[NvramCapacity];
    static const char prefix[] = "macaddr=";
    static const char format[] = "02:00:00:00:00:00";
    static const char digits[] = "0123456789abcdef";
    const size_t field_size = sizeof(prefix) - 1 + sizeof(format);
    if (dynamic_nvram_size > sizeof(nvram)) {
        return -2;
    }
    network_memmove(nvram, dynamic_nvram_image, dynamic_nvram_size);
    const uint32_t a = HAL_GetUIDw0() ^ HAL_GetUIDw2();
    const uint32_t b = HAL_GetUIDw1();
    const uint8_t bytes[] = { 2,
                              (uint8_t)a,
                              (uint8_t)(a >> CHAR_BIT),
                              (uint8_t)(a >> (2 * CHAR_BIT)),
                              (uint8_t)b,
                              (uint8_t)(b >> CHAR_BIT) };
    for (size_t i = 0; i + field_size <= dynamic_nvram_size; ++i) {
        if ((i != 0 && nvram[i - 1] != '\0') || nvram[i + field_size - 1] != '\0' ||
            network_memcmp(nvram + i, prefix, sizeof(prefix) - 1) != 0) {
            continue;
        }
        char* address = nvram + i + sizeof(prefix) - 1;
        for (size_t octet = 0; octet < sizeof(bytes); ++octet) {
            if (octet) {
                *address++ = ':';
            }
            *address++ = digits[bytes[octet] >> NibbleBits];
            *address++ = digits[bytes[octet] & HexMask];
        }
        dynamic_nvram_image = nvram;
        return 0;
    }
    return -3;
}

/* The CMSIS GPIO, clock and SDMMC macros address memory-mapped registers. */
// NOLINTBEGIN(clang-analyzer-core.FixedAddressDereference,performance-no-int-to-ptr)
int wifi_board_initialize(void)
{
    static SD_HandleTypeDef sdio;
    enum
    {
        SdioClockHz = 48000000
    };
    int result = prepare_nvram();
    if (result) {
        return result;
    }
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_SDMMC1_CLK_ENABLE();
    /* Existing PLL1 Q is 48 MHz. No PLL or shared clock-tree reconfiguration. */
    if (__HAL_RCC_GET_SDMMC_SOURCE() != RCC_SDMMCCLKSOURCE_PLL ||
        HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_SDMMC) != SdioClockHz) {
        return -1;
    }
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_10, GPIO_PIN_RESET);
    GPIO_InitTypeDef pin = { 0 };
    pin.Pin = GPIO_PIN_10;
    pin.Mode = GPIO_MODE_OUTPUT_PP;
    pin.Pull = GPIO_NOPULL;
    pin.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &pin);
    sdio.Instance = SDMMC1;
    return (int)stm32_cypal_sdio_hw_init(&sdio);
}

void HAL_SD_MspInit(SD_HandleTypeDef* hsd)
{
    if (hsd->Instance != SDMMC1) {
        return;
    }
    GPIO_InitTypeDef pin = { 0 };
    pin.Mode = GPIO_MODE_AF_PP;
    pin.Pull = GPIO_PULLUP;
    pin.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    pin.Alternate = GPIO_AF12_SDMMC1;
    pin.Pin = GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_11;
    HAL_GPIO_Init(GPIOC, &pin);
    pin.Pin = GPIO_PIN_12;
    pin.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOC, &pin);
    pin.Pin = GPIO_PIN_2;
    pin.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOD, &pin);
}

// NOLINTEND(clang-analyzer-core.FixedAddressDereference,performance-no-int-to-ptr)

void SDMMC1_IRQHandler(void)
{
    _tx_execution_isr_enter();
    stm32_cyhal_sdio_irq_handler();
    _tx_execution_isr_exit();
}

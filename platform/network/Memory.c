#include "Memory.h"
#include "ByteAccess.h"
#include "tx_api.h"
#include <stdint.h>

enum
{
    CacheLineBytes = 32,
    PoolBytes = 128 * 1024
};
/* One pool per network stack. Interrupt masking protects its counters. */
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
static TX_BYTE_POOL pool;
static NetworkMemoryStats statistics;
static int initialized;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)
typedef struct
{
    void* allocation;
    size_t bytes;
} Header;

int network_memory_initialize(void)
{
    static _Alignas(CacheLineBytes)
      __attribute__((section(".network_sdram.pool"))) unsigned char storage[PoolBytes];
    if (initialized) {
        return 1;
    }
    if (tx_byte_pool_create(&pool, "network.memory", storage, sizeof(storage)) != TX_SUCCESS) {
        return 0;
    }
    statistics = (NetworkMemoryStats){ .capacity = sizeof(storage) };
    initialized = 1;
    return 1;
}
void* network_allocate(size_t size)
{
    if (!initialized || size > UINT32_MAX - (CacheLineBytes - 1U) - sizeof(Header)) {
        return NULL;
    }
    void* raw = NULL;
    if (tx_byte_allocate(&pool, &raw, (ULONG)size + (CacheLineBytes - 1U) + sizeof(Header), TX_NO_WAIT) !=
        TX_SUCCESS) {
        UINT previous = tx_interrupt_control(TX_INT_DISABLE);
        ++statistics.failures;
        tx_interrupt_control(previous);
        return NULL;
    }
    unsigned char* base = (unsigned char*)raw + sizeof(Header);
    size_t padding = (-(uintptr_t)base) & (CacheLineBytes - 1U);
    unsigned char* payload = base + padding;
    Header* h = (Header*)(payload - sizeof(Header));
    h->allocation = raw;
    h->bytes = size;
    UINT previous = tx_interrupt_control(TX_INT_DISABLE);
    statistics.used += size;
    ++statistics.allocations;
    if (statistics.used > statistics.peak) {
        statistics.peak = statistics.used;
    }
    tx_interrupt_control(previous);
    return payload;
}
void network_release(void* memory)
{
    if (!memory) {
        return;
    }
    Header* h = (Header*)((unsigned char*)memory - sizeof(Header));
    void* raw = h->allocation;
    size_t size = h->bytes;
    UINT previous = tx_interrupt_control(TX_INT_DISABLE);
    statistics.used -= size;
    tx_interrupt_control(previous);
    tx_byte_release(raw);
}
void* network_callocate(size_t count, size_t size)
{
    if (size && count > SIZE_MAX / size) {
        return NULL;
    }
    void* result = network_allocate(count * size);
    if (result) {
        network_memset(result, 0, count * size);
    }
    return result;
}
void* network_resize(void* memory, size_t size)
{
    if (!memory) {
        return network_allocate(size);
    }
    if (!size) {
        network_release(memory);
        return NULL;
    }
    Header* h = (Header*)((unsigned char*)memory - sizeof(Header));
    if (h->bytes >= size) {
        return memory;
    }
    void* next = network_allocate(size);
    if (next) {
        network_memcpy(next, memory, h->bytes);
        network_release(memory);
    }
    return next;
}
NetworkMemoryStats network_memory_stats(void)
{
    UINT previous = tx_interrupt_control(TX_INT_DISABLE);
    NetworkMemoryStats result = statistics;
    tx_interrupt_control(previous);
    return result;
}

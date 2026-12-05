#include "Mutex.hpp"

#include <cerrno>
#if defined(HAL_PLATFORM_LINUX)
#include <tx_api.h>
#endif

namespace hal::linux
{
    int lock_native(pthread_mutex_t& mutex) noexcept
    {
#if defined(HAL_PLATFORM_LINUX)
        if (_tx_linux_threadx_thread != 0) {
            // A native wait strands the virtual core if ThreadX suspended the owner.
            // Leave the scheduler free to resume it, including during slow host I/O.
            int status{ pthread_mutex_trylock(&mutex) };
            while (status == EBUSY) {
                if (tx_thread_sleep(1U) != TX_SUCCESS) {
                    return EBUSY;
                }
                status = pthread_mutex_trylock(&mutex);
            }
            return status;
        }
#endif
        return pthread_mutex_lock(&mutex);
    }

    void Mutex::lock() noexcept
    {
        if (lock_native(m_mutex) != 0) {
            std::terminate();
        }
    }
}

#ifndef RUNTIME_SEMAPHORE_BASE_H
#define RUNTIME_SEMAPHORE_BASE_H

#include "libstdcxx/backend.hpp"

#include <bits/chrono.h>

#include <cerrno>
#include <cstddef>
#include <exception>
#include <limits>

namespace std _GLIBCXX_VISIBILITY(default)
{
    _GLIBCXX_BEGIN_NAMESPACE_VERSION

    // These public names implement the libstdc++ 16 semaphore interface.
    // NOLINTBEGIN(bugprone-reserved-identifier,readability-identifier-naming)
    class __threadx_semaphore
    {
      public:
        static constexpr ptrdiff_t _S_max{ numeric_limits<int>::max() };

        constexpr explicit __threadx_semaphore(ptrdiff_t count) noexcept
          : m_semaphore{ .initial_count = static_cast<unsigned int>(count) }
        {
            if (count < 0 || count > _S_max) {
                std::terminate();
            }
        }

        __threadx_semaphore(const __threadx_semaphore&) = delete;
        __threadx_semaphore& operator=(const __threadx_semaphore&) = delete;
        __threadx_semaphore(__threadx_semaphore&&) = delete;
        __threadx_semaphore& operator=(__threadx_semaphore&&) = delete;

        ~__threadx_semaphore()
        {
            if (runtime::detail::semaphore_destroy(&m_semaphore) != 0) {
                std::terminate();
            }
        }

        void _M_acquire() noexcept
        {
            if (runtime::detail::semaphore_wait(&m_semaphore) != 0) {
                std::terminate();
            }
        }

        [[nodiscard]] bool _M_try_acquire() noexcept
        {
            const int status{ runtime::detail::semaphore_try_wait(&m_semaphore) };
            if (status != 0 && status != EAGAIN) {
                std::terminate();
            }
            return status == 0;
        }

        ptrdiff_t _M_release(ptrdiff_t update) noexcept
        {
            while (update-- > 0) {
                if (runtime::detail::semaphore_post(&m_semaphore) != 0) {
                    std::terminate();
                }
            }
            // GCC 16 uses the old value only to assert release's documented
            // precondition. For every conforming call, zero satisfies that
            // check; ThreadX does not expose its prior count atomically.
            return 0;
        }

        template<typename Rep, typename Period>
        [[nodiscard]] bool _M_try_acquire_for(const chrono::duration<Rep, Period>& duration)
        {
            return timedWait(timeoutNanoseconds(duration), runtime::detail::SemaphoreTimeout::Relative);
        }

        template<typename Clock, typename Duration>
        [[nodiscard]] bool _M_try_acquire_until(const chrono::time_point<Clock, Duration>& deadline)
        {
            if constexpr (is_same_v<Clock, chrono::steady_clock> || is_same_v<Clock, chrono::system_clock>) {
                constexpr auto mode{ is_same_v<Clock, chrono::steady_clock>
                                       ? runtime::detail::SemaphoreTimeout::Steady
                                       : runtime::detail::SemaphoreTimeout::System };
                return timedWait(timeoutNanoseconds(deadline.time_since_epoch()), mode);
            }
            else {
                // A custom clock can advance at a different rate or be adjusted during a wait.
                while (true) {
                    const auto remaining{ remainingNanoseconds(deadline, Clock::now()) };
                    if (remaining == 0) {
                        return _M_try_acquire();
                    }
                    if (timedWait(remaining, runtime::detail::SemaphoreTimeout::Relative)) {
                        return true;
                    }
                }
            }
        }

        // NOLINTEND(bugprone-reserved-identifier,readability-identifier-naming)

      private:
        template<typename Rep, typename Period>
        static int64_t timeoutNanoseconds(chrono::duration<Rep, Period> value)
        {
            if (!(value > value.zero())) {
                return 0;
            }
            constexpr auto maximum{ numeric_limits<int64_t>::max() };
            if constexpr (is_integral_v<Rep> && nano::den % Period::den == 0 &&
                          Period::num <= maximum / nano::den) {
                constexpr int64_t scale{ Period::num * (nano::den / Period::den) };
                using Count = common_type_t<Rep, int64_t>;
                return static_cast<Count>(value.count()) > static_cast<Count>(maximum / scale)
                         ? maximum
                         : static_cast<int64_t>(value.count()) * scale;
            }
            else {
                using FractionalNanoseconds = chrono::duration<long double, nano>;
                const auto scaled{ chrono::duration<long double>{ value }.count() * nano::den };
                return scaled >= static_cast<long double>(maximum)
                         ? maximum
                         : chrono::ceil<chrono::nanoseconds>(FractionalNanoseconds{ scaled }).count();
            }
        }

        template<typename Clock, typename Duration, typename ClockDuration>
        static int64_t remainingNanoseconds(chrono::time_point<Clock, Duration> deadline,
                                            chrono::time_point<Clock, ClockDuration> current)
        {
            using Rep = typename Duration::rep;
            if constexpr (is_same_v<Duration, ClockDuration> && is_integral_v<Rep> && !is_same_v<Rep, bool>) {
                if (deadline <= current) {
                    return 0;
                }
                // Unsigned subtraction represents the entire distance between two signed epochs.
                using Unsigned = make_unsigned_t<Rep>;
                const auto delta{ static_cast<Unsigned>(
                  static_cast<Unsigned>(deadline.time_since_epoch().count()) -
                  static_cast<Unsigned>(current.time_since_epoch().count())) };
                return timeoutNanoseconds(chrono::duration<Unsigned, typename Duration::period>{ delta });
            }
            else {
                using Seconds = chrono::duration<long double>;
                return timeoutNanoseconds(Seconds{ deadline.time_since_epoch() } -
                                          Seconds{ current.time_since_epoch() });
            }
        }

        bool timedWait(int64_t nanoseconds, runtime::detail::SemaphoreTimeout mode)
        {
            const int status{ runtime::detail::semaphore_timed_wait(&m_semaphore, nanoseconds, mode) };
            if (status != 0 && status != ETIMEDOUT) {
                std::terminate();
            }
            return status == 0;
        }

        runtime::detail::SemaphoreHandle m_semaphore{};
    };

    template<ptrdiff_t>
    // NOLINTNEXTLINE(bugprone-reserved-identifier) -- libstdc++ 16 implementation alias.
    using _Semaphore_impl = __threadx_semaphore;

    _GLIBCXX_END_NAMESPACE_VERSION
} // namespace std

#endif // RUNTIME_SEMAPHORE_BASE_H

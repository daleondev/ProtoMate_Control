#include "Client.hpp"
#include <algorithm>
#include <format>
#include <stdexcept>

namespace ui::motion
{
    bool Client::remoteAuthorizedLocked(std::uint64_t source) const
    {
        if (!source) {
            return true;
        }
        if (!m_remotePermission) {
            return false;
        }
        const auto now{ std::chrono::steady_clock::now() };
        for (const auto& remote : m_remote) {
            if (remote.source == source) {
                return remote.active && now < remote.deadline;
            }
        }
        return false;
    }
    bool Client::remoteAuthorized(std::uint64_t source) const
    {
        std::scoped_lock lock{ m_mutex };
        return source && remoteAuthorizedLocked(source);
    }
    bool Client::remotePermission() const
    {
        std::scoped_lock lock{ m_mutex };
        return m_remotePermission;
    }
    void Client::remotePermission(bool enabled)
    {
        std::scoped_lock lock{ m_mutex };
        m_remotePermission = enabled && m_connected && !m_stopped;
        if (!m_remotePermission) {
            for (auto& remote : m_remote) {
                remote.active = false;
            }
        }
        m_notification->signal();
    }
    std::uint64_t Client::openRemote()
    {
        std::scoped_lock lock{ m_mutex };
        if (!m_remotePermission || !m_nextRemote || m_stopped) {
            return 0;
        }
        for (auto& remote : m_remote) {
            if (!remote.active) {
                remote = { .source = m_nextRemote++,
                           .deadline = std::chrono::steady_clock::now() + REMOTE_TIMEOUT,
                           .active = true };
                m_notification->signal();
                return remote.source;
            }
        }
        return 0;
    }
    void Client::closeRemote(std::uint64_t source)
    {
        std::scoped_lock lock{ m_mutex };
        for (auto& remote : m_remote) {
            if (remote.source == source) {
                remote.active = false;
            }
        }
        m_notification->signal();
    }
    bool Client::renewRemote(std::uint64_t source, std::span<const std::uint64_t> held_jobs)
    {
        std::scoped_lock lock{ m_mutex };
        if (!source || !remoteAuthorizedLocked(source) || held_jobs.size() > MAX_JOBS) {
            return false;
        }
        const auto now{ std::chrono::steady_clock::now() };
        const auto renewable{ [&](const auto id) {
            const auto found{ std::ranges::find_if(
              m_jobs, [=](const auto& job) { return job->info.id == id && job->info.source == source; }) };
            // An expired gesture cannot be revived even if the worker has not
            // yet processed its deadline. Completed jobs may leave the list.
            if (found == m_jobs.end()) {
                // A completion can race the client's next heartbeat. A known
                // terminal job from this generation needs no renewal and must
                // not invalidate supervision of its other active jobs.
                const auto history{ std::span{ m_history->jobs }.first(m_history->count) };
                return std::ranges::any_of(history, [=](const auto& job) {
                    return job.id == id && job.source == source && terminal(job.state);
                });
            }
            return terminal((*found)->info.state) ||
                   ((*found)->input_deadline && now < *(*found)->input_deadline);
        } };
        if (!std::ranges::all_of(held_jobs, renewable)) {
            return false;
        }
        for (auto& remote : m_remote) {
            if (remote.source == source) {
                remote.deadline = now + REMOTE_TIMEOUT;
            }
        }
        for (auto& job : m_jobs) {
            if (job->info.source == source && job->input_deadline && now < *job->input_deadline) {
                const bool held{ std::ranges::contains(held_jobs, job->info.id) };
                job->input_deadline = held ? now + REMOTE_TIMEOUT : now;
            }
        }
        m_notification->signal();
        return true;
    }
    void Client::checkRawOwnerLocked(std::uint8_t axes, std::uint64_t source) const
    {
        for (const auto& job : m_jobs) {
            const bool cleaned{ terminal(job->info.state) && !job->handle && !job->program &&
                                !job->reservation && !job->preparing };
            if (!cleaned && job->info.family == ::motion::Family::Motor && (job->info.axes & axes) &&
                job->info.source != source) {
                throw std::runtime_error(std::format(
                  "Busy: raw queue belongs to another source (job #{}); stop or wait", job->info.id));
            }
        }
    }
    void Client::superviseJog(std::uint64_t id)
    {
        std::scoped_lock lock{ m_mutex };
        auto job{ findLocked(id) };
        if (job->info.source || terminal(job->info.state) || job->info.state == JobState::Stopping) {
            return;
        }
        job->input_deadline = std::chrono::steady_clock::now() + INPUT_TIMEOUT;
        m_notification->signal();
    }
    void Client::renewJogInput(std::uint64_t id)
    {
        std::scoped_lock lock{ m_mutex };
        const auto now{ std::chrono::steady_clock::now() };
        for (auto& job : m_jobs) {
            if (job->info.id == id && !job->info.source && job->input_deadline &&
                now < *job->input_deadline) {
                job->input_deadline = now + INPUT_TIMEOUT;
            }
        }
    }
    void Client::releaseJogInput()
    {
        std::array<std::uint64_t, MAX_JOBS> ids{};
        unsigned count{};
        {
            std::scoped_lock lock{ m_mutex };
            for (auto& job : m_jobs) {
                if (!job->info.source && job->input_deadline) {
                    job->input_deadline.reset();
                    ids[count++] = job->info.id;
                }
            }
        }
        for (unsigned i{}; i < count; ++i) {
            cancelAsync(ids[i]);
        }
    }
    void Client::expireInputs()
    {
        std::array<std::uint64_t, MAX_JOBS> ids{};
        unsigned count{};
        {
            std::scoped_lock lock{ m_mutex };
            const auto now{ std::chrono::steady_clock::now() };
            for (auto& remote : m_remote) {
                if (remote.active && now >= remote.deadline) {
                    remote.active = false;
                }
            }
            for (auto& job : m_jobs) {
                const bool expired{ (job->info.source && !remoteAuthorizedLocked(job->info.source)) ||
                                    (job->input_deadline && now >= *job->input_deadline) };
                if (terminal(job->info.state) || job->info.state == JobState::Stopping) {
                    job->input_deadline.reset();
                }
                else if (expired) {
                    job->input_deadline.reset();
                    ids[count++] = job->info.id;
                }
            }
        }
        // Cancellation uses the existing action/urgent paths. Raw motor actions
        // abort, while axis/robot actions select their local stopping branch.
        for (unsigned i{}; i < count; ++i) {
            cancelAsync(ids[i]);
        }
    }
}

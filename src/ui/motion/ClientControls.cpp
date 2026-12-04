#include "Client.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>
namespace ui::motion
{
    using namespace std::chrono_literals;
    void Client::setObserver(std::function<void()> observer) { m_observer = std::move(observer); }
    std::chrono::steady_clock::time_point Client::receivedAt() const
    {
        std::scoped_lock lock{ m_mutex };
        return m_receivedAt;
    }
    unsigned Client::copyJobs(unsigned offset, std::span<JobInfo> output, unsigned* total) const
    {
        std::scoped_lock lock{ m_mutex };
        if (total) {
            *total = m_history->count + static_cast<unsigned>(m_jobs.size());
        }
        // Select newest IDs without allocating or duplicating the history pool.
        std::uint64_t before{ UINT64_MAX };
        unsigned written{};
        for (unsigned n{ 0 }; n < offset + output.size(); ++n) {
            const JobInfo* selected{};
            auto consider{ [&](const JobInfo& j) {
                if (j.id < before && (!selected || j.id > selected->id)) {
                    selected = &j;
                }
            } };
            for (unsigned i{ 0 }; i < m_history->count; ++i) {
                consider(m_history->jobs[i]);
            }
            for (const auto& j : m_jobs) {
                consider(j->info);
            }
            if (!selected) {
                break;
            }
            before = selected->id;
            if (n >= offset) {
                output[written++] = *selected;
            }
        }
        return written;
    }
    bool Client::requestAsync(const ::motion::MotorRequest& value,
                              Completion completion,
                              std::uint64_t source)
    {
        std::scoped_lock lock{ m_mutex };
        if (m_stopped || !m_connected || (source && !remoteAuthorizedLocked(source))) {
            return false;
        }
        if (value.operation == ::motion::MotorOperation::Speed ||
            value.operation == ::motion::MotorOperation::Defaults) {
            checkRawOwnerLocked(
              value.motor == ::motion::MotorId::All ? ALL_AXES : std::uint8_t(1U << unsigned(value.motor)),
              source);
        }
        if (value.operation == ::motion::MotorOperation::Disable) {
            if (m_disable) {
                return false;
            }
            for (auto& call : m_calls) {
                if (call) {
                    call->cancelled = true;
                    call->readiness = {};
                    call->handle.reset();
                }
            }
            m_disable.emplace(ControlCall{ .request = value,
                                           .completion = std::move(completion),
                                           .source = source,
                                           .handle = {},
                                           .readiness = {} });
            m_notification->signal();
            return true;
        }
        if (m_disable) {
            return false;
        }
        for (auto& slot : m_calls) {
            if (!slot) {
                slot.emplace(ControlCall{ .request = value,
                                          .completion = std::move(completion),
                                          .source = source,
                                          .handle = {},
                                          .readiness = {} });
                m_notification->signal();
                return true;
            }
        }
        return false;
    }
    void Client::stopAsync(std::uint8_t axes, bool abort)
    {
        std::array<std::optional<std::stop_source>, MAX_JOBS> sources{};
        unsigned n{};
        {
            std::scoped_lock lock{ m_mutex };
            axes &= ALL_AXES;
            for (const auto& job : m_jobs) {
                if (!terminal(job->info.state) && (job->info.axes & axes)) {
                    job->info.state = JobState::Stopping;
                    sources[n++] = job->stop;
                    if (job->handle) {
                        job->handle->requestCancel();
                    }
                    if (job->program) {
                        job->program->requestCancel();
                    }
                }
            }
            if (m_connected) {
                m_stopAxes |= axes;
                if (abort) {
                    m_abortAxes |= axes;
                }
            }
        }
        for (auto& source : sources) {
            if (source) {
                source->request_stop();
            }
        }
        m_notification->signal();
    }
    void Client::cancelAsync(std::uint64_t id)
    {
        std::optional<std::stop_source> source{};
        std::uint8_t axes{};
        {
            std::scoped_lock lock{ m_mutex };
            const auto found{ std::ranges::find_if(m_jobs, [&](const auto& j) { return j->info.id == id; }) };
            if (found == m_jobs.end() || terminal((*found)->info.state)) {
                return;
            }
            auto& job{ **found };
            source = job.stop;
            job.info.state = JobState::Stopping;
            if (job.handle) {
                job.handle->requestCancel();
            }
            if (job.program) {
                job.program->requestCancel();
            }
            if (job.reservation) {
                axes = job.info.axes;
            }
        }
        source->request_stop();
        if (axes) {
            stopAsync(axes);
        }
        m_notification->signal();
    }
    void Client::serviceCallLocked(std::optional<ControlCall>& slot, bool urgent, ControlBatch& batch)
    {
        if (!slot) {
            return;
        }
        if (slot->cancelled || (slot->source && !remoteAuthorizedLocked(slot->source))) {
            batch.results[batch.count] = std::unexpected(pnm::msg::ServiceError::Cancelled);
        }
        else if (!m_connected || m_stopped) {
            batch.results[batch.count] = std::unexpected(pnm::msg::ServiceError::TransportError);
        }
        else {
            if (!slot->handle) {
                slot->handle.emplace(
                  (urgent ? m_urgent : m_commands).request(slot->request, REQUEST_TIMEOUT));
                slot->readiness = pnm::msg::watch(*slot->handle, [n = m_notification] { n->signal(); });
            }
            if (!slot->handle->ready()) {
                return;
            }
            batch.results[batch.count] = slot->handle->get();
            if (batch.results[batch.count]) {
                m_commandGeneration =
                  std::max(m_commandGeneration.value_or(0), batch.results[batch.count]->command_generation);
            }
        }
        batch.callbacks[batch.count++] = std::move(slot->completion);
        slot.reset();
    }
    void Client::finishStopLocked(pnm::msg::PendingCall<::motion::trajectory::Packet>& call)
    {
        const auto response{ call.get() };
        // Local job completion still comes from its action; an ACK is not proof of rest.
        const auto decoded{ response ? ::motion::trajectory::decode_reply(*response)
                                     : std::unexpected(::motion::trajectory::Error::Unknown) };
        if (!decoded || decoded->error != ::motion::trajectory::Error::None) {
            for (auto& job : m_jobs) {
                if (job->info.state == JobState::Stopping) {
                    job->info.state = JobState::Unknown;
                    job->info.error = decoded ? decoded->error : decoded.error();
                }
            }
        }
        m_stopReady = {};
        m_stopCall.reset();
    }
    void Client::serviceStopLocked()
    {
        if (m_stopCall && m_stopCall->ready()) {
            finishStopLocked(*m_stopCall);
        }
        if (!m_connected) {
            m_stopAxes = m_abortAxes = 0;
            m_stopReady = {};
            m_stopCall.reset();
        }
        if (m_connected && m_boot && m_stopAxes && !m_stopCall) {
            namespace tr = ::motion::trajectory;
            tr::Request request{ .operation = m_abortAxes ? tr::Operation::Abort : tr::Operation::Stop,
                                 .boot = m_boot };
            request.axes = m_abortAxes ? m_abortAxes : m_stopAxes;
            m_stopCall.emplace(m_control.request(tr::encode(request), REQUEST_TIMEOUT));
            m_stopReady = pnm::msg::watch(*m_stopCall, [n = m_notification] { n->signal(); });
            m_stopAxes &= ~request.axes;
            m_abortAxes &= ~request.axes;
        }
    }
    void Client::serviceControls()
    {
        ControlBatch batch{};
        expireInputs();
        {
            std::scoped_lock lock{ m_mutex };
            serviceCallLocked(m_disable, true, batch);
            for (auto& slot : m_calls) {
                serviceCallLocked(slot, false, batch);
            }
            serviceStopLocked();
        }
        for (unsigned i{ 0 }; i < batch.count; ++i) {
            if (batch.callbacks[i]) {
                batch.callbacks[i](std::move(batch.results[i]));
            }
        }
        if (m_observer) {
            m_observer();
        }
    }
}

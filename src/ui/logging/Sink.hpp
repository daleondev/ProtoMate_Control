#pragma once

#include "common/diagnostics/LogRecord.hpp"
#include "ui/reports/Archive.hpp"

namespace ui::logging
{
    // Local UI records go directly to the console, without passing through ICC.
    // Queued console entries may outlive the archive.
    class Sink final : public pnm::log::SinkBase<Sink>
    {
      public:
        explicit Sink(const std::shared_ptr<reports::Archive>& archive = {})
          : m_archive{ archive }
        {
        }
        void observe(const pnm::log::RecordView& record) noexcept override;
        bool isOpen() const override;
        pnm::Result<> open() override;
        pnm::Result<> close() override;
        pnm::Result<std::size_t> write(std::span<const std::byte> data) override;
        pnm::Result<> flush() override;

      private:
        std::weak_ptr<reports::Archive> m_archive;
        std::mutex m_mutex;
        ::reports::Producer m_producer{ ::reports::Core::UI };
    };
}

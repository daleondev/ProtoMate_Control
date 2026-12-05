#include "Sink.hpp"
#include "ui/cli/Console.hpp"

namespace ui::logging
{
    void Sink::observe(const pnm::log::RecordView& record) noexcept
    {
        if (const auto archive{ m_archive.lock() }) {
            const auto level{ archive->level() };
            if (level != pnm::log::Level::Off && record.level >= level) {
                try {
                    std::scoped_lock lock{ m_mutex };
                    static_cast<void>(archive->submit(m_producer.capture(record)));
                } catch (...) {
                    archive->transportLoss(1U);
                }
            }
        }
    }

    bool Sink::isOpen() const { return true; }
    pnm::Result<> Sink::open() { return {}; }
    pnm::Result<> Sink::close() { return {}; }
    pnm::Result<> Sink::flush() { return {}; }

    pnm::Result<std::size_t> Sink::write(std::span<const std::byte> data)
    {
        if (data.empty()) {
            return 0U;
        }
        // Character views may alias an existing byte buffer without copying.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        const auto text{ std::string_view{ reinterpret_cast<const char*>(data.data()), data.size() } };
        std::string line{ "[UI] " };
        line += text;
        cli::write_log(line);
        return data.size();
    }
}

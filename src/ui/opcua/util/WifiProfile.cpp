#include "WifiProfile.hpp"
#include <algorithm>
#include <limits>
#include <ranges>
#include <utility>

namespace ui::opcua::util
{
    namespace
    {
        constexpr unsigned BITS_PER_BYTE{ std::numeric_limits<unsigned char>::digits };
        constexpr unsigned char PROFILE_TAG{ 'A' }, FIRST_PRINTABLE{ ' ' }, DELETE_CONTROL{ 0x7f };
        constexpr std::uint32_t CRC_POLYNOMIAL{ 0xEDB88320U };

        constexpr bool printable(unsigned char value) noexcept
        {
            return value >= FIRST_PRINTABLE && value != DELETE_CONTROL;
        }

        std::uint32_t checksum(std::span<const unsigned char> data) noexcept
        {
            std::uint32_t crc{ std::numeric_limits<std::uint32_t>::max() };
            for (const auto value : data) {
                crc ^= value;
                for (unsigned i{}; i < BITS_PER_BYTE; ++i) {
                    crc = (crc >> 1) ^ (CRC_POLYNOMIAL & (0U - (crc & 1)));
                }
            }
            return ~crc;
        }

        bool valid_string(std::span<const unsigned char> data, std::size_t minimum) noexcept
        {
            const auto end{ std::ranges::find(data, 0) };
            return end != data.end() && std::cmp_greater_equal(end - data.begin(), minimum) &&
                   std::ranges::all_of(data.begin(), end, printable) &&
                   std::ranges::all_of(end, data.end(), [](auto c) { return c == 0; });
        }
    }

    bool WifiCredentials::valid(std::string_view ssid, std::string_view password) noexcept
    {
        return !ssid.empty() && ssid.size() <= services::limits::WIFI_SSID_BYTES &&
               password.size() >= services::limits::WIFI_PASSWORD_MIN_BYTES &&
               password.size() <= services::limits::WIFI_PASSWORD_MAX_BYTES &&
               std::ranges::all_of(ssid, printable) && std::ranges::all_of(password, [](unsigned char ch) {
            return printable(ch) && ch < DELETE_CONTROL;
        });
    }

    void erase_credentials(void* memory, std::size_t size) noexcept
    {
        auto* out{ static_cast<volatile unsigned char*>(memory) };
        while (size--) {
            *out++ = 0;
        }
    }

    WifiProfile::Record WifiProfile::encode() const noexcept
    {
        Record record{};
        record[0] = PROFILE_TAG;
        record[1] = 'P';
        record[2] = 1;
        record[3] = enabled;
        for (std::size_t i{}; i < sizeof(generation); ++i) {
            record[sizeof(std::uint32_t) + i] = static_cast<unsigned char>(generation >> (i * BITS_PER_BYTE));
        }
        std::ranges::copy(credentials.ssid, record.begin() + SSID_OFFSET);
        std::ranges::copy(credentials.password, record.begin() + PASSWORD_OFFSET);
        const auto crc{ checksum(std::span{ record }.first(CRC_OFFSET)) };
        for (std::size_t i{}; i < sizeof(crc); ++i) {
            record[CRC_OFFSET + i] = static_cast<unsigned char>(crc >> (i * BITS_PER_BYTE));
        }
        return record;
    }

    bool WifiProfile::decode(std::span<const unsigned char> record, WifiProfile& output) noexcept
    {
        if (record.size() != Record{}.size() || record[0] != PROFILE_TAG || record[1] != 'P' ||
            record[2] != 1 || record[3] > 1) {
            return false;
        }
        std::uint32_t crc{};
        for (std::size_t i{}; i < sizeof(crc); ++i) {
            crc |= static_cast<std::uint32_t>(record[CRC_OFFSET + i]) << (i * BITS_PER_BYTE);
        }
        const auto ssid{ record.subspan(SSID_OFFSET, output.credentials.ssid.size()) };
        const auto password{ record.subspan(PASSWORD_OFFSET, output.credentials.password.size()) };
        if (crc != checksum(record.first(CRC_OFFSET)) || !valid_string(ssid, 1) ||
            !valid_string(password, services::limits::WIFI_PASSWORD_MIN_BYTES) ||
            std::ranges::any_of(password, [](unsigned char ch) { return ch >= DELETE_CONTROL; })) {
            return false;
        }
        std::uint64_t generation{};
        for (std::size_t i{}; i < sizeof(generation); ++i) {
            generation |= static_cast<std::uint64_t>(record[sizeof(std::uint32_t) + i])
                          << (i * BITS_PER_BYTE);
        }
        if (!generation) {
            return false;
        }
        output.generation = generation;
        output.enabled = record[3] != 0;
        std::ranges::copy(ssid, output.credentials.ssid.begin());
        std::ranges::copy(password, output.credentials.password.begin());
        return true;
    }
}

#pragma once
#include "Journal.hpp"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace hal::crash::slot
{
    constexpr std::size_t FLASHWORD_WORDS{ 8 };
    using Word = std::array<std::uint32_t, FLASHWORD_WORDS>;
    constexpr std::size_t BYTES{ 512 };
    constexpr std::size_t COMMIT_OFFSET{ BYTES - (3 * sizeof(Word)) },
      ACK_OFFSET{ BYTES - (2 * sizeof(Word)) };
    constexpr std::uint32_t MAGIC{ 0x31524D50U }, COMMIT{ 0x31434D50U }, ACK{ 0x31414D50U },
      ERASED{ UINT32_MAX };

    struct Payload
    {
        std::uint32_t magic{ MAGIC }, version{ 1 };
        Record record{};
    };
    static_assert(sizeof(Payload) % sizeof(Word) == 0 && sizeof(Payload) <= COMMIT_OFFSET);
    using Words = std::array<Word, sizeof(Payload) / sizeof(Word)>;

    constexpr auto crc(const Words& words) noexcept -> std::uint32_t
    {
        constexpr unsigned byte_bits{ 8 };
        constexpr std::uint32_t reflected_polynomial{ 0xEDB88320U };
        std::uint32_t value{ UINT32_MAX };
        for (const auto& word : words) {
            for (auto part : word) {
                for (unsigned byte{}; byte < sizeof(part); ++byte, part >>= byte_bits) {
                    value ^= static_cast<std::uint8_t>(part);
                    for (unsigned bit{}; bit != byte_bits; ++bit) {
                        value = (value >> 1U) ^ ((0U - (value & 1U)) & reflected_polynomial);
                    }
                }
            }
        }
        return ~value;
    }

    constexpr Word marker(std::uint32_t kind, std::uint32_t checksum) noexcept
    {
        return { kind, ~kind, checksum, ~checksum, kind, ~kind, checksum, ~checksum };
    }

    template<class Media>
    bool blank(Media& media, std::size_t at) noexcept
    {
        Word word{};
        for (std::size_t offset{}; offset < BYTES; offset += sizeof(Word)) {
            if (!media.read(at + offset, word)) {
                return false;
            }
            for (auto part : word) {
                if (part != ERASED) {
                    return false;
                }
            }
        }
        return true;
    }

    // The slot has already been checked and reserved. Never overwrite an ECC word.
    template<class Media>
    bool capture(Media& media, std::size_t at, const Record& record) noexcept
    {
        const auto words{ std::bit_cast<Words>(Payload{ .record = record }) };
        for (std::size_t index{}; index < words.size(); ++index) {
            if (!media.program(at + (index * sizeof(Word)), words[index])) {
                return false;
            }
        }
        return media.program(at + COMMIT_OFFSET, marker(COMMIT, crc(words)));
    }

    enum class State : std::uint8_t
    {
        Missing,
        Pending,
        Consumed
    };
    template<class Media>
    State recover(Media& media, std::size_t at, Record& record) noexcept
    {
        Word commit{};
        Word ack{};
        if (!media.read(at + COMMIT_OFFSET, commit) || commit != marker(COMMIT, commit[2])) {
            return State::Missing;
        }
        for (auto offset{ ACK_OFFSET }; offset < BYTES; offset += sizeof(Word)) {
            if (media.read(at + offset, ack) && ack == marker(ACK, commit[2])) {
                return State::Consumed;
            }
        }
        Words words{};
        for (std::size_t index{}; index < words.size(); ++index) {
            if (!media.read(at + (index * sizeof(Word)), words[index])) {
                return State::Missing;
            }
        }
        const auto payload{ std::bit_cast<Payload>(words) };
        if (payload.magic != MAGIC || payload.version != 1 || crc(words) != commit[2]) {
            return State::Missing;
        }
        record = payload.record;
        return State::Pending;
    }

    template<class Media>
    bool acknowledge(Media& media, std::size_t at, const Record& archived) noexcept
    {
        const auto archived_words{ std::bit_cast<Words>(Payload{ .record = archived }) };
        const auto check{ crc(archived_words) };
        Word commit{};
        if (!media.read(at + COMMIT_OFFSET, commit) || commit != marker(COMMIT, check)) {
            return false;
        }
        Word ack{};
        for (auto offset{ ACK_OFFSET }; offset < BYTES; offset += sizeof(Word)) {
            if (!media.read(at + offset, ack)) {
                continue;
            }
            if (ack == marker(ACK, check)) {
                return true;
            }
            bool blank{ true };
            for (auto part : ack) {
                blank = blank && part == ERASED;
            }
            if (blank) {
                return media.program(at + offset, marker(ACK, check));
            }
        }
        // Both acknowledgment writes were interrupted. This caller has already
        // verified the durable archive file. Advance this boot's cursor; the
        // same record may be presented for idempotent import at another boot.
        return true;
    }
}

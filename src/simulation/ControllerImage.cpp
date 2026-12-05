#include "assets/EmbeddedAssets.hpp"

namespace simulation::assets
{
    namespace
    {
        // ELF bytes include NULs. The compiler determines the size from the linked image.
        // NOLINTBEGIN(cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,bugprone-string-literal-with-embedded-nul)
        alignas(16) constinit const unsigned char M4[]{
#embed PROTOMATE_M4_IMAGE
        };
        alignas(16) constinit const unsigned char M7[]{
#embed PROTOMATE_M7_IMAGE
        };
        // NOLINTEND(cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,bugprone-string-literal-with-embedded-nul)
        constexpr std::size_t ELF64_HEADER_BYTES{ 64 };
        static_assert(sizeof(M4) >= ELF64_HEADER_BYTES && sizeof(M7) >= ELF64_HEADER_BYTES);
    }
    std::span<const std::byte> m4_image() noexcept { return std::as_bytes(std::span{ M4 }); }
    std::span<const std::byte> m7_image() noexcept { return std::as_bytes(std::span{ M7 }); }
}

#include "ui/opcua/util/WifiProfile.hpp"
#include <cstring>
#include <gtest/gtest.h>

using ui::opcua::util::WifiProfile;

TEST(WifiProfile, VersionedRecordAndAllTruncationOrCorruptionBoundaries)
{
    WifiProfile source{};
    std::strcpy(source.credentials.ssid.data(), "test-network");
    std::strcpy(source.credentials.password.data(), "test-only-password");
    source.generation = 0x102030405060708ULL;
    source.enabled = false;
    const auto record{ source.encode() };
    WifiProfile decoded{};
    ASSERT_TRUE(WifiProfile::decode(record, decoded));
    EXPECT_FALSE(decoded.enabled);
    EXPECT_EQ(decoded.generation, source.generation);
    EXPECT_EQ(decoded.credentials.ssid, source.credentials.ssid);
    EXPECT_EQ(decoded.credentials.password, source.credentials.password);
    for (std::size_t i{}; i < record.size(); ++i) {
        EXPECT_FALSE(WifiProfile::decode(std::span{ record }.first(i), decoded));
        auto damaged{ record };
        damaged[i] ^= 1;
        EXPECT_FALSE(WifiProfile::decode(damaged, decoded));
    }
}

TEST(WifiProfile, InvalidCredentialsOrUncommittedGenerationAreRejected)
{
    WifiProfile source{};
    std::strcpy(source.credentials.ssid.data(), "test-network");
    std::strcpy(source.credentials.password.data(), "password");
    WifiProfile decoded{};
    EXPECT_FALSE(WifiProfile::decode(source.encode(), decoded));
    source.generation = 1;
    ASSERT_TRUE(WifiProfile::decode(source.encode(), decoded));
    source.credentials.password[2] = '\n';
    EXPECT_FALSE(WifiProfile::decode(source.encode(), decoded));
    source.credentials.password.fill('x');
    EXPECT_FALSE(WifiProfile::decode(source.encode(), decoded));
}

TEST(WifiProfile, ProvisioningAndStoredCredentialsUseTheSameByteBoundaries)
{
    using ui::opcua::util::WifiCredentials;
    const std::string ssid(ui::services::limits::WIFI_SSID_BYTES, 's');
    const std::string password(ui::services::limits::WIFI_PASSWORD_MAX_BYTES, 'p');
    EXPECT_TRUE(WifiCredentials::valid(ssid, password));
    EXPECT_TRUE(WifiCredentials::valid("café", "password"));
    EXPECT_FALSE(WifiCredentials::valid("hotspot", "passwörd"));
    EXPECT_FALSE(WifiCredentials::valid(ssid + 's', password));
    EXPECT_FALSE(WifiCredentials::valid(ssid, password + 'p'));
    EXPECT_FALSE(WifiCredentials::valid("", password));
    EXPECT_FALSE(WifiCredentials::valid(ssid, "1234567"));
    for (const char control : { '\0', '\n', '\x1b', '\x7f' }) {
        auto invalid{ ssid };
        invalid.back() = control;
        EXPECT_FALSE(WifiCredentials::valid(invalid, password));
        EXPECT_FALSE(WifiCredentials::valid(ssid, invalid));
    }
}

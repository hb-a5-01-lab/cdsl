#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <limits>
#include <ostream>
#include <string>

#include "core/config.hpp"
#include "test_helpers.hpp"

namespace {

struct MalformedConfigCase {
    const char* name;
    const char* filename;
    std::string content;
};

void PrintTo(const MalformedConfigCase& c, std::ostream* os) {
    *os << c.name << " (" << c.filename << ")";
}

class ConfigTest : public ::testing::Test {
protected:
    std::filesystem::path write_file(const char* filename, const std::string& content) {
        const auto path = tmp_.path() / filename;
        std::ofstream out(path, std::ios::binary);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        return path;
    }

    cdsl::test::TempDir tmp_;
};

TEST_F(ConfigTest, LoadsExampleConfigAndQueries) {
    const std::filesystem::path example_path =
        std::filesystem::path(CDSL_SOURCE_DIR) / "example-config.xml";
    auto cfg = cdsl::core::load_config_from_file(example_path);
    ASSERT_TRUE(cfg.has_value()) << cfg.error();

    EXPECT_EQ(*cdsl::core::arduino_port(*cfg), "/dev/ttyUSBX");
    EXPECT_EQ(*cdsl::core::arduino_baud_rate(*cfg), 123456);
    EXPECT_TRUE(*cdsl::core::component_exists(*cfg, "component_1"));
    EXPECT_TRUE(*cdsl::core::component_exists(*cfg, "component_2"));
    EXPECT_FALSE(*cdsl::core::component_exists(*cfg, "missing"));
    EXPECT_EQ(*cdsl::core::component_id(*cfg, "component_1"), 0u);
    EXPECT_EQ(*cdsl::core::component_id(*cfg, "component_2"), 1u);
    EXPECT_FLOAT_EQ(*cdsl::core::component_default(*cfg, "component_1"), 0.0f);
    EXPECT_TRUE(*cdsl::core::value_within_limits(*cfg, "component_1", 0.0f));
    EXPECT_TRUE(*cdsl::core::value_within_limits(*cfg, "component_1", 180.0f));
    EXPECT_FALSE(*cdsl::core::value_within_limits(*cfg, "component_1", -0.01f));
    EXPECT_FALSE(*cdsl::core::value_within_limits(*cfg, "component_1", 180.01f));
    EXPECT_FALSE(*cdsl::core::value_within_limits(*cfg, "component_1",
                                                  std::numeric_limits<float>::quiet_NaN()));
    EXPECT_FALSE(*cdsl::core::value_within_limits(*cfg, "component_1",
                                                  std::numeric_limits<float>::infinity()));
}

TEST_F(ConfigTest, BoundaryValuesMissingSectionsDuplicatesAndNegativeLimits) {
    const auto cfg_path = write_file("config.xml", R"(<?xml version="1.0" encoding="UTF-8"?>
<config>
    <arduino>
        <port>/dev/ttyACM0</port>
        <baud_rate> +115200 </baud_rate>
    </arduino>
    <component>
        <!-- comment node should be ignored -->
        <MAX_ID>
            <id>255</id>
            <min>-90</min>
            <max>90</max>
            <default>-15</default>
        </MAX_ID>
        <DUP>
            <id>1</id>
            <min>0</min>
            <max>10</max>
        </DUP>
        <DUP>
            <id>2</id>
            <min>20</min>
            <max>30</max>
            <default>25</default>
        </DUP>
        <INVERTED>
            <id>3</id>
            <min>100</min>
            <max>50</max>
        </INVERTED>
    </component>
</config>)");

    auto cfg = cdsl::core::load_config_from_file(cfg_path);
    ASSERT_TRUE(cfg.has_value()) << cfg.error();
    EXPECT_EQ(*cdsl::core::arduino_baud_rate(*cfg), 115200);
    EXPECT_EQ(*cdsl::core::component_id(*cfg, "MAX_ID"), 255u);
    EXPECT_FLOAT_EQ(*cdsl::core::component_default(*cfg, "MAX_ID"), -15.0f);
    EXPECT_TRUE(*cdsl::core::value_within_limits(*cfg, "MAX_ID", -90.0f));
    EXPECT_FALSE(*cdsl::core::value_within_limits(*cfg, "MAX_ID", -90.1f));

    // Duplicate component name uses later entry.
    EXPECT_EQ(*cdsl::core::component_id(*cfg, "DUP"), 2u);
    EXPECT_FLOAT_EQ(*cdsl::core::component_default(*cfg, "DUP"), 25.0f);
    EXPECT_FALSE(*cdsl::core::value_within_limits(*cfg, "DUP", 5.0f));
    EXPECT_TRUE(*cdsl::core::value_within_limits(*cfg, "DUP", 25.0f));

    // Inverted range rejects all values.
    EXPECT_FALSE(*cdsl::core::value_within_limits(*cfg, "INVERTED", 75.0f));

    // Missing <arduino> and <component> sections default cleanly.
    const auto minimal_path = write_file("minimal.xml", "<config></config>");
    auto min_cfg = cdsl::core::load_config_from_file(minimal_path);
    ASSERT_TRUE(min_cfg.has_value()) << min_cfg.error();
    EXPECT_EQ(*cdsl::core::arduino_port(*min_cfg), "");
    EXPECT_EQ(*cdsl::core::arduino_baud_rate(*min_cfg), 0);
    EXPECT_FALSE(*cdsl::core::component_exists(*min_cfg, "ANY"));
    EXPECT_FALSE(*cdsl::core::value_within_limits(*min_cfg, "ANY", 0.0f));
    EXPECT_EQ(cdsl::core::component_id(*min_cfg, "ANY").error(), "no components configured");
    EXPECT_EQ(cdsl::core::component_default(*min_cfg, "ANY").error(), "no components configured");
}

TEST_F(ConfigTest, MissingAndDirectoryConfigPathsFailCleanly) {
    auto missing = cdsl::core::load_config_from_file(tmp_.path() / "nonexistent.xml");
    ASSERT_FALSE(missing.has_value());
    EXPECT_NE(missing.error().find("failed to read config:"), std::string::npos);

    const auto dir_as_file = tmp_.path() / "dir_cfg";
    std::filesystem::create_directories(dir_as_file);
    auto dir_res = cdsl::core::load_config_from_file(dir_as_file);
    ASSERT_FALSE(dir_res.has_value());
    EXPECT_NE(dir_res.error().find("failed to read config:"), std::string::npos);
}

class MalformedConfigParamTest
    : public ConfigTest
    , public ::testing::WithParamInterface<MalformedConfigCase> {};

TEST_P(MalformedConfigParamTest, RejectsInvalidXmlOrOutOfRangeFields) {
    const auto& param = GetParam();
    const auto path = write_file(param.filename, param.content);
    auto res = cdsl::core::load_config_from_file(path);
    ASSERT_FALSE(res.has_value());
    EXPECT_NE(res.error().find("failed to parse config:"), std::string::npos) << res.error();
}

INSTANTIATE_TEST_SUITE_P(
    Config, MalformedConfigParamTest,
    ::testing::Values(
        MalformedConfigCase{"EmptyFile", "empty.xml", ""},
        MalformedConfigCase{"UnclosedTag", "unclosed.xml", "<config><arduino></config>"},
        MalformedConfigCase{"WrongRoot", "wrong_root.xml", "<other><arduino/></other>"},
        MalformedConfigCase{"NestedRoot", "nested_root.xml",
                            "<wrapper><config></config></wrapper>"},
        MalformedConfigCase{"NegativeId", "id_neg.xml",
                            "<config><component><A><id>-1</id></A></component></config>"},
        MalformedConfigCase{"IdAbove255", "id_256.xml",
                            "<config><component><A><id>256</id></A></component></config>"},
        MalformedConfigCase{"EmptyId", "id_empty.xml",
                            "<config><component><A><id></id></A></component></config>"},
        MalformedConfigCase{"NonNumericBaud", "bad_baud.xml",
                            "<config><arduino><baud_rate>fast</baud_rate></arduino></config>"},
        MalformedConfigCase{"FloatMin", "bad_min.xml",
                            "<config><component><A><min>1.5</min></A></component></config>"},
        MalformedConfigCase{
            "EmbeddedNulByte", "nul_byte.xml",
            std::string("<config><arduino><port>/dev/tty") + '\0' + "0</port></arduino></config>"}),
    [](const ::testing::TestParamInfo<MalformedConfigCase>& info) { return info.param.name; });

TEST_F(ConfigTest, LoadConfigUsesHomeDirectory) {
    cdsl::test::ScopedEnvVar env_home("HOME", tmp_.path().string());

    EXPECT_FALSE(cdsl::core::load_config().has_value());

    const auto cfg_dir = tmp_.path() / ".config" / "cdsl";
    std::filesystem::create_directories(cfg_dir);
    std::filesystem::copy_file(std::filesystem::path(CDSL_SOURCE_DIR) / "example-config.xml",
                               cfg_dir / "config.xml");

    auto cfg = cdsl::core::load_config();
    ASSERT_TRUE(cfg.has_value()) << cfg.error();
    EXPECT_TRUE(*cdsl::core::component_exists(*cfg, "component_1"));
}

}  // namespace

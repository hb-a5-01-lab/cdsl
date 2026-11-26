#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>

#include "core/config.hpp"
#include "test_helpers.hpp"

namespace {

class ScopedEnvHome {
public:
    explicit ScopedEnvHome(const std::filesystem::path& new_home) {
        if (const char* old = std::getenv("HOME")) {
            had_old_ = true;
            old_ = old;
        }
        ::setenv("HOME", new_home.c_str(), 1);
    }

    ~ScopedEnvHome() {
        if (had_old_) {
            ::setenv("HOME", old_.c_str(), 1);
        } else {
            ::unsetenv("HOME");
        }
    }

    ScopedEnvHome(const ScopedEnvHome&) = delete;
    ScopedEnvHome& operator=(const ScopedEnvHome&) = delete;

private:
    bool had_old_ = false;
    std::string old_;
};

TEST(ConfigTest, LoadsExampleConfigAndQueries) {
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

TEST(ConfigTest, BoundaryValuesMissingSectionsDuplicatesAndNegativeLimits) {
    cdsl::test::TempDir tmp;
    const auto cfg_path = tmp.path() / "config.xml";
    {
        std::ofstream out(cfg_path);
        out << R"(<?xml version="1.0" encoding="UTF-8"?>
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
</config>)";
    }

    auto cfg = cdsl::core::load_config_from_file(cfg_path);
    ASSERT_TRUE(cfg.has_value()) << cfg.error();
    EXPECT_EQ(*cdsl::core::arduino_baud_rate(*cfg), 115200);
    EXPECT_EQ(*cdsl::core::component_id(*cfg, "MAX_ID"), 255u);
    EXPECT_FLOAT_EQ(*cdsl::core::component_default(*cfg, "MAX_ID"), -15.0f);
    EXPECT_TRUE(*cdsl::core::value_within_limits(*cfg, "MAX_ID", -90.0f));
    EXPECT_FALSE(*cdsl::core::value_within_limits(*cfg, "MAX_ID", -90.1f));

    // Duplicate component name uses later entry
    EXPECT_EQ(*cdsl::core::component_id(*cfg, "DUP"), 2u);
    EXPECT_FLOAT_EQ(*cdsl::core::component_default(*cfg, "DUP"), 25.0f);
    EXPECT_FALSE(*cdsl::core::value_within_limits(*cfg, "DUP", 5.0f));
    EXPECT_TRUE(*cdsl::core::value_within_limits(*cfg, "DUP", 25.0f));

    // Inverted range rejects all values
    EXPECT_FALSE(*cdsl::core::value_within_limits(*cfg, "INVERTED", 75.0f));

    // Missing <arduino> and <component> sections default cleanly
    const auto minimal_path = tmp.path() / "minimal.xml";
    {
        std::ofstream out(minimal_path);
        out << "<config></config>";
    }
    auto min_cfg = cdsl::core::load_config_from_file(minimal_path);
    ASSERT_TRUE(min_cfg.has_value()) << min_cfg.error();
    EXPECT_EQ(*cdsl::core::arduino_port(*min_cfg), "");
    EXPECT_EQ(*cdsl::core::arduino_baud_rate(*min_cfg), 0);
    EXPECT_FALSE(*cdsl::core::component_exists(*min_cfg, "ANY"));
    EXPECT_FALSE(*cdsl::core::value_within_limits(*min_cfg, "ANY", 0.0f));
    EXPECT_EQ(cdsl::core::component_id(*min_cfg, "ANY").error(), "no components configured");
    EXPECT_EQ(cdsl::core::component_default(*min_cfg, "ANY").error(), "no components configured");
}

TEST(ConfigTest, FailurePathsAndMalformedXml) {
    cdsl::test::TempDir tmp;

    // Missing file
    auto missing = cdsl::core::load_config_from_file(tmp.path() / "nonexistent.xml");
    ASSERT_FALSE(missing.has_value());
    EXPECT_NE(missing.error().find("failed to read config:"), std::string::npos);

    // Directory instead of file
    const auto dir_as_file = tmp.path() / "dir_cfg";
    std::filesystem::create_directories(dir_as_file);
    auto dir_res = cdsl::core::load_config_from_file(dir_as_file);
    ASSERT_FALSE(dir_res.has_value());
    EXPECT_NE(dir_res.error().find("failed to read config:"), std::string::npos);

    const auto write_and_fail = [&](const char* name, const std::string& content) {
        const auto p = tmp.path() / name;
        std::ofstream out(p, std::ios::binary);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.close();
        auto r = cdsl::core::load_config_from_file(p);
        EXPECT_FALSE(r.has_value()) << "expected failure for " << name;
        if (!r) {
            EXPECT_NE(r.error().find("failed to parse config:"), std::string::npos)
                << name << ": " << r.error();
        }
    };

    write_and_fail("empty.xml", "");
    write_and_fail("unclosed.xml", "<config><arduino></config>");
    write_and_fail("wrong_root.xml", "<other><arduino/></other>");
    write_and_fail("nested_root.xml", "<wrapper><config></config></wrapper>");
    write_and_fail("id_neg.xml", "<config><component><A><id>-1</id></A></component></config>");
    write_and_fail("id_256.xml", "<config><component><A><id>256</id></A></component></config>");
    write_and_fail("id_empty.xml", "<config><component><A><id></id></A></component></config>");
    write_and_fail("bad_baud.xml",
                   "<config><arduino><baud_rate>fast</baud_rate></arduino></config>");
    write_and_fail("bad_min.xml", "<config><component><A><min>1.5</min></A></component></config>");
    write_and_fail("nul_byte.xml", std::string("<config><arduino><port>/dev/tty") + '\0' +
                                       "0</port></arduino></config>");
}

TEST(ConfigTest, LoadConfigUsesHomeDirectory) {
    cdsl::test::TempDir tmp;
    ScopedEnvHome env_home(tmp.path());

    // Missing ~/.config/cdsl/config.xml
    EXPECT_FALSE(cdsl::core::load_config().has_value());

    const auto cfg_dir = tmp.path() / ".config" / "cdsl";
    std::filesystem::create_directories(cfg_dir);
    std::filesystem::copy_file(std::filesystem::path(CDSL_SOURCE_DIR) / "example-config.xml",
                               cfg_dir / "config.xml");

    auto cfg = cdsl::core::load_config();
    ASSERT_TRUE(cfg.has_value()) << cfg.error();
    EXPECT_TRUE(*cdsl::core::component_exists(*cfg, "component_1"));
}

}  // namespace

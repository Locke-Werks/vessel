/**
 * @file tests/unit/test_config_legacy.cpp
 * @brief Test adoption of config and state files saved under upstream names.
 */
#include "../tests_common.h"

#include <filesystem>
#include <fstream>
#include <src/config.h>
#include <src/file_handler.h>

namespace fs = std::filesystem;

class ConfigLegacyFileTest: public ::testing::Test {
protected:
  void SetUp() override {
    dir = fs::temp_directory_path() / "vessel_config_legacy_test";
    fs::remove_all(dir);
    fs::create_directories(dir);
  }

  void TearDown() override {
    fs::remove_all(dir);
  }

  void write(const fs::path &path, const std::string &content) {
    std::ofstream out {path};
    out << content;
  }

  fs::path dir;
};

TEST_F(ConfigLegacyFileTest, CopiesLegacyWhenTargetMissing) {
  write(dir / "sunshine.conf", "port = 47989\n");
  EXPECT_TRUE(config::adopt_legacy_file(dir / "vessel.conf", "vessel.conf", "sunshine.conf"));
  EXPECT_EQ(file_handler::read_file((dir / "vessel.conf").string().c_str()), "port = 47989\n");
  EXPECT_TRUE(fs::exists(dir / "sunshine.conf"));
}

TEST_F(ConfigLegacyFileTest, LeavesExistingTargetAlone) {
  write(dir / "sunshine.conf", "old\n");
  write(dir / "vessel.conf", "new\n");
  EXPECT_FALSE(config::adopt_legacy_file(dir / "vessel.conf", "vessel.conf", "sunshine.conf"));
  EXPECT_EQ(file_handler::read_file((dir / "vessel.conf").string().c_str()), "new\n");
}

TEST_F(ConfigLegacyFileTest, NothingToAdopt) {
  EXPECT_FALSE(config::adopt_legacy_file(dir / "vessel_state.json", "vessel_state.json", "sunshine_state.json"));
  EXPECT_FALSE(fs::exists(dir / "vessel_state.json"));
}

TEST_F(ConfigLegacyFileTest, IgnoresUserChosenPath) {
  write(dir / "sunshine.conf", "old\n");
  EXPECT_FALSE(config::adopt_legacy_file(dir / "custom.conf", "vessel.conf", "sunshine.conf"));
  EXPECT_FALSE(fs::exists(dir / "custom.conf"));
}

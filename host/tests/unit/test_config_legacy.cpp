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

TEST_F(ConfigLegacyFileTest, MigrationDropsSampleBubblesCommand) {
  const auto legacy = dir / "install" / "config";
  const auto target = dir / "programdata" / "config";
  fs::create_directories(legacy);
  write(legacy / "vessel.conf", "port = 47989\nserver_cmd = [{\"name\":\"Bubbles\",\"cmd\":\"bubbles.scr\",\"elevated\":false}]\nmarker = 1\n");

  EXPECT_TRUE(config::migrate_legacy_dir(target, legacy));
  EXPECT_EQ(file_handler::read_file((target / "vessel.conf").string().c_str()), "port = 47989\nmarker = 1\n");
  // The old copy is left exactly as it was.
  EXPECT_NE(file_handler::read_file((legacy / "vessel.conf").string().c_str()).find("bubbles.scr"), std::string::npos);
}

TEST_F(ConfigLegacyFileTest, MigratesLegacyDirByCopy) {
  const auto legacy = dir / "install" / "config";
  const auto target = dir / "programdata" / "config";
  fs::create_directories(legacy / "credentials");
  write(legacy / "vessel.conf", "port = 47989\n");
  write(legacy / "apps.json", "{}\n");
  write(legacy / "vessel_state.json", "{\"root\":{}}\n");
  write(legacy / "credentials" / "cacert.pem", "cert\n");

  EXPECT_TRUE(config::migrate_legacy_dir(target, legacy));
  EXPECT_EQ(file_handler::read_file((target / "vessel.conf").string().c_str()), "port = 47989\n");
  EXPECT_EQ(file_handler::read_file((target / "apps.json").string().c_str()), "{}\n");
  EXPECT_EQ(file_handler::read_file((target / "vessel_state.json").string().c_str()), "{\"root\":{}}\n");
  EXPECT_EQ(file_handler::read_file((target / "credentials" / "cacert.pem").string().c_str()), "cert\n");
  // Copied, not moved: the previous binary still finds its config after a revert.
  EXPECT_TRUE(fs::exists(legacy / "vessel.conf"));
  EXPECT_TRUE(fs::exists(legacy / "credentials" / "cacert.pem"));
}

TEST_F(ConfigLegacyFileTest, MigratesIntoPrecreatedDirs) {
  // The installer creates config\ and an empty credentials\ before the first start.
  const auto legacy = dir / "install" / "config";
  const auto target = dir / "programdata" / "config";
  fs::create_directories(legacy / "credentials");
  fs::create_directories(target / "credentials");
  write(legacy / "vessel.conf", "a\n");
  write(legacy / "credentials" / "cakey.pem", "key\n");

  EXPECT_TRUE(config::migrate_legacy_dir(target, legacy));
  EXPECT_EQ(file_handler::read_file((target / "vessel.conf").string().c_str()), "a\n");
  EXPECT_EQ(file_handler::read_file((target / "credentials" / "cakey.pem").string().c_str()), "key\n");
}

TEST_F(ConfigLegacyFileTest, MigratesPreRenameLegacyDir) {
  const auto legacy = dir / "install" / "config";
  const auto target = dir / "programdata" / "config";
  fs::create_directories(legacy);
  write(legacy / "sunshine.conf", "old\n");

  EXPECT_TRUE(config::migrate_legacy_dir(target, legacy));
  EXPECT_TRUE(fs::exists(target / "sunshine.conf"));
}

TEST_F(ConfigLegacyFileTest, MigrationSkippedWhenTargetConfigured) {
  const auto legacy = dir / "install" / "config";
  const auto target = dir / "programdata" / "config";
  fs::create_directories(legacy);
  fs::create_directories(target);
  write(legacy / "vessel.conf", "old\n");
  write(legacy / "apps.json", "old\n");
  write(target / "vessel.conf", "new\n");

  EXPECT_FALSE(config::migrate_legacy_dir(target, legacy));
  EXPECT_EQ(file_handler::read_file((target / "vessel.conf").string().c_str()), "new\n");
  EXPECT_FALSE(fs::exists(target / "apps.json"));
}

TEST_F(ConfigLegacyFileTest, MigrationSkippedWithoutLegacyConfig) {
  const auto legacy = dir / "install" / "config";
  const auto target = dir / "programdata" / "config";
  fs::create_directories(legacy);
  write(legacy / "vessel.log", "log\n");

  EXPECT_FALSE(config::migrate_legacy_dir(target, legacy));
  EXPECT_FALSE(fs::exists(target / "vessel.log"));
  EXPECT_FALSE(config::migrate_legacy_dir(target, dir / "missing"));
  EXPECT_FALSE(config::migrate_legacy_dir(target, fs::path {}));
}

TEST_F(ConfigLegacyFileTest, MigrationSkippedWhenSameDir) {
  const auto same = dir / "config";
  fs::create_directories(same);
  write(same / "sunshine.conf", "old\n");
  EXPECT_FALSE(config::migrate_legacy_dir(same, same));
}

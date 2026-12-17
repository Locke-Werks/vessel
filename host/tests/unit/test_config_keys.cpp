/**
 * @file tests/unit/test_config_keys.cpp
 * @brief Keep config::known_keys in step with what apply_config reads.
 */
#include "../tests_common.h"

#include <algorithm>
#include <regex>
#include <set>
#include <src/config.h>
#include <src/file_handler.h>
#include <string>

namespace {
  /// Keys named in apply_config: the second argument of every *_f(vars, ...)
  /// helper, and every direct vars.find. Read from the source so a key added
  /// to the parser cannot be forgotten in the list.
  std::set<std::string> parsed_keys() {
    const auto src = file_handler::read_file(SUNSHINE_SOURCE_DIR "/src/config.cpp");
    const auto start = src.find("void apply_config(");
    EXPECT_NE(start, std::string::npos);
    const std::string body = src.substr(start);

    std::set<std::string> keys;
    for (const auto *pattern : {R"(_f\(\s*vars,\s*\"([a-z0-9_]+)\")", R"(vars\.find\(\"([a-z0-9_]+)\")"}) {
      const std::regex re {pattern};
      for (std::sregex_iterator it {body.begin(), body.end(), re}, end; it != end; ++it) {
        keys.insert((*it)[1].str());
      }
    }
    return keys;
  }
}  // namespace

TEST(ConfigKnownKeys, CoversEveryKeyTheParserReads) {
  const auto &known = config::known_keys();
  const auto parsed = parsed_keys();
  ASSERT_GT(parsed.size(), 50u);
  for (const auto &k : parsed) {
    EXPECT_NE(std::find(known.begin(), known.end(), k), known.end()) << "missing from known_keys: " << k;
  }
}

TEST(ConfigKnownKeys, ListsNothingTheParserIgnores) {
  const auto parsed = parsed_keys();
  for (auto k : config::known_keys()) {
    EXPECT_TRUE(parsed.count(std::string {k})) << "known_keys entry not read by apply_config: " << k;
  }
}

TEST(ConfigKnownKeys, IsSortedAndUnique) {
  const auto &known = config::known_keys();
  EXPECT_TRUE(std::is_sorted(known.begin(), known.end()));
  EXPECT_EQ(std::adjacent_find(known.begin(), known.end()), known.end());
}

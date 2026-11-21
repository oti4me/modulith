/* Copyright 2026 Modulith contributors
 *
 * Modulith is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Modulith is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Modulith.  If not, see <http://www.gnu.org/licenses/>.
 */

// Legacy (upstream synth) file support, D-006: detected by extension, labelled, found in
// pack folders, and loaded through the normal preset path. Uses temporary folders only.

#include <catch2/catch_test_macros.hpp>

#include "juce_engine.h"
#include "preset_serializer.h"
#include "synth_base.h"
#include "synth_constants.h"
#include "user_paths.h"

namespace {
  struct TemporaryFolder {
      File root = File::getSpecialLocation(File::tempDirectory)
                      .getChildFile("modulith-legacy-test-" + String(Random::getSystemRandom().nextInt64()));
      TemporaryFolder() { root.createDirectory(); }
      ~TemporaryFolder() { root.deleteRecursively(); }
  };
} // namespace

TEST_CASE("Legacy files are recognised by extension and labelled", "[legacy]") {
  CHECK(UserPaths::isLegacyFile(File("/x/Bass.vital")));
  CHECK(UserPaths::isLegacyFile(File("/x/Pad.VITAL")));
  CHECK(UserPaths::isLegacyFile(File("/x/Table.vitaltable")));
  CHECK(UserPaths::isLegacyFile(File("/x/Shape.vitallfo")));
  CHECK(UserPaths::isLegacyFile(File("/x/Pack.vitalbank")));
  CHECK_FALSE(UserPaths::isLegacyFile(File("/x/Bass.modulith")));
  CHECK_FALSE(UserPaths::isLegacyFile(File("/x/Loop.wav")));

  CHECK(UserPaths::displayName(File("/x/Bass.vital")) == "Bass (Legacy)");
  CHECK(UserPaths::displayName(File("/x/Bass.modulith")) == "Bass");

  CHECK(UserPaths::isJsonWavetable(File("/x/T.modulithtable")));
  CHECK(UserPaths::isJsonWavetable(File("/x/T.vitaltable")));
  CHECK_FALSE(UserPaths::isJsonWavetable(File("/x/T.wav")));
}

TEST_CASE("Open filters accept legacy extensions; save formats stay Modulith", "[legacy]") {
  CHECK(String(modulith::kPresetExtensionsList).contains("*.vital"));
  CHECK(String(modulith::kPresetExtensionsList).contains("*.modulith"));
  CHECK(String(modulith::kLfoExtensionsList).contains("*.vitallfo"));
  CHECK(String(modulith::kWavetableExtensionsList).contains("*.vitaltable"));
  CHECK(String(modulith::kBankExtensionsList).contains("*.vitalbank"));
  CHECK(modulith::kPresetExtension == "modulith");
}

TEST_CASE("Pack folders are found in a data folder, including User and packs", "[legacy]") {
  TemporaryFolder folder;
  folder.root.getChildFile("Presets").createDirectory();
  folder.root.getChildFile("Factory Pack").getChildFile("Presets").createDirectory();
  folder.root.getChildFile("User").getChildFile("Presets").createDirectory();
  folder.root.getChildFile("Not A Pack").createDirectory();

  std::vector<File> found = UserPaths::findDirectories(folder.root, "Presets");
  CHECK(found.size() == 3);
  CHECK(UserPaths::findDirectories(folder.root.getChildFile("missing"), "Presets").empty());
}

TEST_CASE("A legacy preset file loads through the normal preset path", "[legacy]") {
  TemporaryFolder folder;
  json state;
  {
    HeadlessSynth source;
    source.getControls()["filter_1_cutoff"]->set(42.0f);
    state = PresetSerializer::stateToJson(&source);
  }
  File legacy_file = folder.root.getChildFile("Old Patch.vital");
  REQUIRE(legacy_file.replaceWithText(String(state.dump())));

  HeadlessSynth synth;
  std::string error;
  REQUIRE(synth.loadFromFile(legacy_file, error));
  CHECK(error.empty());
  CHECK(synth.getControls()["filter_1_cutoff"]->value() == 42.0f);
  CHECK(synth.getActiveFile() == legacy_file);
  CHECK(UserPaths::isLegacyFile(synth.getActiveFile()));
}

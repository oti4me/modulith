/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include "juce_engine.h"

#include <string>
#include <vector>

// Where presets, wavetables, skins, samples and LFOs live: the data directory, the user
// folders and the extra folders listed in the config (S6/F3, from upstream LoadSave).
class UserPaths {
  public:
    class FileSorterAscending {
      public:
        FileSorterAscending() { }

        static int compareElements(File a, File b) {
          return a.getFullPathName().toLowerCase().compareNatural(b.getFullPathName().toLowerCase());
        }

      private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FileSorterAscending)
    };

    static const std::string kUserDirectoryName;
    static const std::string kPresetFolderName;
    static const std::string kWavetableFolderName;
    static const std::string kSkinFolderName;
    static const std::string kSampleFolderName;
    static const std::string kLfoFolderName;
    static const std::string kAdditionalWavetableFoldersName;
    static const std::string kAdditionalSampleFoldersName;

    static File getDefaultSkin();
    static File getDataDirectory();

    // Legacy (upstream synth) support, D-006. The upstream default data folder is scanned
    // read-only alongside Modulith's own, so an existing library shows up without importing.
    static File getLegacyDataDirectory();
    static bool isLegacyFile(const File& file);
    static String displayName(const File& file); // file name, plus " (Legacy)" for legacy files
    static bool isJsonWavetable(const File& file);
    // <root>/<folder_name> and <root>/<pack>/<folder_name> for every pack folder in root.
    static std::vector<File> findDirectories(const File& root, const String& folder_name);
    static std::vector<File> getDirectories(const String& folder_name);
    static std::vector<File> getPresetDirectories();
    static std::vector<File> getWavetableDirectories();
    static std::vector<File> getSkinDirectories();
    static std::vector<File> getSampleDirectories();
    static std::vector<File> getLfoDirectories();
    static File getUserDirectory();
    static File getUserPresetDirectory();
    static File getUserWavetableDirectory();
    static File getUserSkinDirectory();
    static File getUserSampleDirectory();
    static File getUserLfoDirectory();
    static void getAllFilesOfTypeInDirectories(Array<File>& files, const String& extensions,
                                               const std::vector<File>& directories);
    static void getAllPresets(Array<File>& presets);
    static void getAllWavetables(Array<File>& wavetables);
    static void getAllSkins(Array<File>& skins);
    static void getAllLfos(Array<File>& lfos);
    static void getAllSamples(Array<File>& samples);
    static void getAllUserPresets(Array<File>& presets);
    static void getAllUserWavetables(Array<File>& wavetables);
    static void getAllUserLfos(Array<File>& lfos);
    static void getAllUserSamples(Array<File>& samples);
    static File getShiftedFile(const String directory_name, const String& extensions,
                               const std::string& additional_folders_name, const File& current_file, int shift);

  private:
    UserPaths() = delete;
};

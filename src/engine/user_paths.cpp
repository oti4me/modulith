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

#include "user_paths.h"

#include "synth_constants.h"
#include "user_config.h"

namespace {
  const std::string kLinuxUserDataDirectory = "~/.local/share/modulith/";
} // namespace

const std::string UserPaths::kUserDirectoryName = "User";
const std::string UserPaths::kPresetFolderName = "Presets";
const std::string UserPaths::kWavetableFolderName = "Wavetables";
const std::string UserPaths::kSkinFolderName = "Skins";
const std::string UserPaths::kSampleFolderName = "Samples";
const std::string UserPaths::kLfoFolderName = "LFOs";
const std::string UserPaths::kAdditionalWavetableFoldersName = "wavetable_folders";
const std::string UserPaths::kAdditionalSampleFoldersName = "sample_folders";

File UserPaths::getDefaultSkin() {
#if defined(JUCE_DATA_STRUCTURES_H_INCLUDED)
  PropertiesFile::Options config_options;
  config_options.applicationName = "Modulith";
  config_options.osxLibrarySubFolder = "Application Support";
  config_options.filenameSuffix = "skin";

#ifdef LINUX
  config_options.folderName = "." + String(ProjectInfo::projectName).toLowerCase();
#else
  config_options.folderName = String(ProjectInfo::projectName).toLowerCase();
#endif

  return config_options.getDefaultFile();
#else
  return File();
#endif
}

File UserPaths::getDataDirectory() {
  json data = UserConfig::getConfigJson();
  if (data.count("data_directory")) {
    std::string path = data["data_directory"];
    File folder(path);
    if (folder.exists() && folder.isDirectory())
      return folder;
  }

#ifdef LINUX
  File directory = File(kLinuxUserDataDirectory);
  String xdg_data_home = SystemStats::getEnvironmentVariable("XDG_DATA_HOME", {});

  if (!xdg_data_home.trim().isEmpty())
    directory = File(xdg_data_home).getChildFile("modulith");

#elif defined(__APPLE__)
  File home_directory = File::getSpecialLocation(File::userHomeDirectory);
  File directory = home_directory.getChildFile("Music").getChildFile("Modulith");
#else
  File documents_dir = File::getSpecialLocation(File::userDocumentsDirectory);
  File directory = documents_dir.getChildFile("Modulith");
#endif

  return directory;
}

std::vector<File> UserPaths::getDirectories(const String& folder_name) {
  File data_dir = getDataDirectory();
  std::vector<File> directories;

  if (!data_dir.exists() || !data_dir.isDirectory())
    return directories;

  Array<File> sub_folders;
  sub_folders.add(data_dir);
  data_dir.findChildFiles(sub_folders, File::findDirectories, false);
  for (const File& sub_folder : sub_folders) {
    File directory = sub_folder.getChildFile(folder_name);
    if (directory.exists() && directory.isDirectory())
      directories.push_back(directory);
  }

  return directories;
}

std::vector<File> UserPaths::getPresetDirectories() {
  return getDirectories(kPresetFolderName);
}

std::vector<File> UserPaths::getWavetableDirectories() {
  return getDirectories(kWavetableFolderName);
}

std::vector<File> UserPaths::getSkinDirectories() {
  return getDirectories(kSkinFolderName);
}

std::vector<File> UserPaths::getSampleDirectories() {
  return getDirectories(kSampleFolderName);
}

std::vector<File> UserPaths::getLfoDirectories() {
  return getDirectories(kLfoFolderName);
}

File UserPaths::getUserDirectory() {
  File directory = getDataDirectory().getChildFile(kUserDirectoryName);
  if (!directory.exists())
    directory.createDirectory();
  return directory;
}

File UserPaths::getUserPresetDirectory() {
  File directory = getUserDirectory().getChildFile(kPresetFolderName);
  if (!directory.exists())
    directory.createDirectory();
  return directory;
}

File UserPaths::getUserWavetableDirectory() {
  File directory = getUserDirectory().getChildFile(kWavetableFolderName);
  if (!directory.exists())
    directory.createDirectory();
  return directory;
}

File UserPaths::getUserSkinDirectory() {
  File directory = getUserDirectory().getChildFile(kSkinFolderName);
  if (!directory.exists())
    directory.createDirectory();
  return directory;
}

File UserPaths::getUserSampleDirectory() {
  File directory = getUserDirectory().getChildFile(kSampleFolderName);
  if (!directory.exists())
    directory.createDirectory();
  return directory;
}

File UserPaths::getUserLfoDirectory() {
  File directory = getUserDirectory().getChildFile(kLfoFolderName);
  if (!directory.exists())
    directory.createDirectory();
  return directory;
}

void UserPaths::getAllFilesOfTypeInDirectories(Array<File>& files, const String& extensions,
                                               const std::vector<File>& directories) {
  files.clear();
  for (const File& directory : directories) {
    if (directory.exists() && directory.isDirectory())
      directory.findChildFiles(files, File::findFiles, true, extensions);
  }
}

void UserPaths::getAllPresets(Array<File>& presets) {
  getAllFilesOfTypeInDirectories(presets, String("*.") + modulith::kPresetExtension, getPresetDirectories());
}

void UserPaths::getAllWavetables(Array<File>& wavetables) {
  getAllFilesOfTypeInDirectories(wavetables, modulith::kWavetableExtensionsList, getWavetableDirectories());
}

void UserPaths::getAllSkins(Array<File>& skins) {
  getAllFilesOfTypeInDirectories(skins, String("*.") + modulith::kSkinExtension, getSkinDirectories());
}

void UserPaths::getAllLfos(Array<File>& lfos) {
  getAllFilesOfTypeInDirectories(lfos, String("*.") + modulith::kLfoExtension, getLfoDirectories());
}

void UserPaths::getAllSamples(Array<File>& samples) {
  getAllFilesOfTypeInDirectories(samples, "*.wav", getSampleDirectories());
}

void UserPaths::getAllUserPresets(Array<File>& presets) {
  std::vector<File> directories = { getDataDirectory().getChildFile(kPresetFolderName), getUserPresetDirectory() };
  getAllFilesOfTypeInDirectories(presets, String("*.") + modulith::kPresetExtension, directories);
}

void UserPaths::getAllUserWavetables(Array<File>& wavetables) {
  std::vector<File> directories = { getDataDirectory().getChildFile(kWavetableFolderName),
                                    getUserWavetableDirectory() };
  getAllFilesOfTypeInDirectories(wavetables, modulith::kWavetableExtensionsList, directories);
}

void UserPaths::getAllUserLfos(Array<File>& lfos) {
  std::vector<File> directories = { getDataDirectory().getChildFile(kLfoFolderName), getUserLfoDirectory() };
  getAllFilesOfTypeInDirectories(lfos, String("*.") + modulith::kLfoExtension, directories);
}

void UserPaths::getAllUserSamples(Array<File>& samples) {
  std::vector<File> directories = { getDataDirectory().getChildFile(kSampleFolderName), getUserSampleDirectory() };
  getAllFilesOfTypeInDirectories(samples, "*.wav", directories);
}

File UserPaths::getShiftedFile(const String directory_name, const String& extensions,
                               const std::string& additional_folders_name, const File& current_file, int shift) {
  FileSorterAscending file_sorter;

  std::vector<File> directories = getDirectories(directory_name);
  std::vector<std::string> additional = UserConfig::getAdditionalFolders(additional_folders_name);
  for (const std::string& path : additional)
    directories.push_back(File(path));

  Array<File> all_files;
  getAllFilesOfTypeInDirectories(all_files, extensions, directories);
  if (all_files.isEmpty())
    return File();

  all_files.sort(file_sorter);
  int index = all_files.indexOf(current_file);
  if (index < 0)
    return all_files[0];
  return all_files[(index + shift + all_files.size()) % all_files.size()];
}

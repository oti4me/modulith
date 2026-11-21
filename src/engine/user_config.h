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
#include "json/json.h"

#include <set>
#include <string>
#include <utility>
#include <vector>

using json = nlohmann::json;

namespace modulith {
  class StringLayout;
}

class MidiManager;

// The user's settings file and favorites: window size, skin, MIDI learn map, keyboard
// layout, data directory, extra folders, logs (S6/F3, from upstream LoadSave).
class UserConfig {
  public:
    static File getConfigFile();
    static void writeCrashLog(String crash_log);
    static void writeErrorLog(String error_log);
    static File getFavoritesFile();
    static json getConfigJson();
    static json getFavoritesJson();
    static void addFavorite(const File& new_favorite);
    static void removeFavorite(const File& old_favorite);
    static std::set<std::string> getFavorites();
    static void saveJsonToConfig(json config_state);
    static void saveJsonToFavorites(json favorites_json);
    static void saveAuthor(std::string author);
    static void saveVersionConfig();
    static void saveLoadedSkin(const std::string& name);
    static void saveAnimateWidgets(bool animate_widgets);
    static void saveDisplayHzFrequency(bool display_hz);
    static void saveWindowSize(float window_size);
    static void saveLayoutConfig(modulith::StringLayout* layout);
    static void saveMidiMapConfig(MidiManager* midi_manager);
    static void loadConfig(MidiManager* midi_manager, modulith::StringLayout* layout = nullptr);
    static bool hasDataDirectory();
    static void saveDataDirectory(const File& data_directory);
    static bool isInstalled();
    static bool wasUpgraded();
    static std::string getLoadedSkin();
    static bool shouldAnimateWidgets();
    static bool displayHzFrequency();
    static int getOversamplingAmount();
    static float loadWindowSize();
    static String loadVersion();
    static std::wstring getComputerKeyboardLayout();
    static std::string getAuthor();
    static std::pair<wchar_t, wchar_t> getComputerKeyboardOctaveControls();
    static void saveAdditionalFolders(const std::string& name, std::vector<std::string> folders);
    static std::vector<std::string> getAdditionalFolders(const std::string& name);

  private:
    UserConfig() = delete;
};

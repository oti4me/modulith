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

#include "module_actions.h"

#include "synth_base.h"
#include "user_paths.h"

void ModuleActions::addMenuItems(PopupItems& options, int base) {
  options.addItem(base + kCopy, "Copy settings");
  options.addItem(base + kPaste, "Paste settings");
  options.addItem(base + kSave, "Save module preset...");
  options.addItem(base + kLoad, "Load module preset...");
}

bool ModuleActions::handle(int result, int base, SynthBase* synth, const std::string& id,
                           std::unique_ptr<FileChooser>& chooser) {
  if (synth == nullptr || result < base || result >= base + kNumActions)
    return false;

  File directory = UserPaths::getUserDirectory().getChildFile("Modules");
  switch (result - base) {
    case kCopy: SystemClipboard::copyTextToClipboard(synth->moduleToJson(id).dump(2)); break;
    case kPaste: {
      json data = json::parse(SystemClipboard::getTextFromClipboard().toStdString(), nullptr, false);
      if (!data.is_discarded())
        synth->moduleFromJson(id, data);
      break;
    }
    case kSave: {
      if (!directory.exists())
        directory.createDirectory();
      json data = synth->moduleToJson(id);
      std::string name = data.value("name", id);
      chooser = std::make_unique<FileChooser>("Save Module Preset",
                                              directory.getChildFile(String(name)).withFileExtension(kExtension),
                                              String("*.") + kExtension);
      int flags = FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles |
          FileBrowserComponent::warnAboutOverwriting;
      chooser->launchAsync(flags, [data](const FileChooser& file_chooser) {
        File file = file_chooser.getResult();
        if (file != File())
          file.withFileExtension(kExtension).replaceWithText(data.dump(2));
      });
      break;
    }
    case kLoad: {
      chooser = std::make_unique<FileChooser>("Load Module Preset", directory, String("*.") + kExtension);
      int flags = FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles;
      chooser->launchAsync(flags, [synth, id](const FileChooser& file_chooser) {
        File file = file_chooser.getResult();
        if (!file.existsAsFile())
          return;
        json data = json::parse(file.loadFileAsString().toStdString(), nullptr, false);
        if (!data.is_discarded())
          synth->moduleFromJson(id, data);
      });
      break;
    }
    default: break;
  }
  return true;
}

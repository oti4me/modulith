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

#include "modulith_editor.h"

#include "fx_presets.h"

ModulithEditor::ModulithEditor(ModulithProcessor& processor) :
    juce::AudioProcessorEditor(processor), processor_(processor),
    context_(processor.host(), [&processor](int oversample) { processor.setOversampling(oversample); }) {
  context_.setLayout(&processor.layout());
  context_.setMasterVolume = [&processor](float normalized) { processor.setMasterVolume(normalized); };
  context_.masterVolumeGesture = [&processor](bool starting) { processor.masterVolumeGesture(starting); };
#if MODULITH_FX
  // Modulith FX keeps its presets beside the synth's (and shares its tables and themes).
  context_.setLibraryRoot(context_.library().root().getSiblingFile("FX Presets"));
  context_.setEffectPlugin(true);
  modulith::patch::installFactoryFxPresets(context_.library().root());
#endif
  modulith::ui2::loadThemePreference(context_.themesFolder());
  main_ = std::make_unique<modulith::ui2::MainEditor>(context_);
  addAndMakeVisible(*main_);
  // A new theme: the editor is built again, so nothing keeps a colour of the old one.
  context_.reloadEditor = [safe = juce::Component::SafePointer<ModulithEditor>(this)] {
    if (safe == nullptr)
      return;
    safe->main_ = nullptr;
    safe->main_ = std::make_unique<modulith::ui2::MainEditor>(safe->context_);
    safe->addAndMakeVisible(*safe->main_);
    safe->main_->setBounds(safe->getLocalBounds());
    safe->repaint();
  };
  setOpaque(true);
  setResizable(true, true);
  setResizeLimits(900, 600, 3000, 2000);
  const modulith::ui2::EditorLayout& layout = processor.layout();
  if (layout.width > 0 && layout.height > 0)
    setSize(juce::jlimit(900, 3000, layout.width), juce::jlimit(600, 2000, layout.height));
  else
    setSize(modulith::ui2::MainEditor::kDefaultWidth,
            context_.effectPlugin() ? modulith::ui2::MainEditor::kDefaultFxHeight : modulith::ui2::MainEditor::kDefaultHeight);
  sized_ = true;
}

ModulithEditor::~ModulithEditor() = default;

#if JUCE_MAC
void modulithHideTitlebarSeparator(void* native_view);
#endif

// The editor covers its whole view in the body colour, so no row of the host's window shows
// through at an edge.
void ModulithEditor::paint(juce::Graphics& g) {
  g.fillAll(modulith::ui2::skin::kBody);
}

// The host puts the editor in its window some time after creating it: look for that window
// for a few seconds and take the hairline off its title bar.
void ModulithEditor::parentHierarchyChanged() {
  window_checks_ = 0;
  startTimer(100);
}

void ModulithEditor::timerCallback() {
#if JUCE_MAC
  if (juce::ComponentPeer* peer = getPeer())
    modulithHideTitlebarSeparator(peer->getNativeHandle());
#endif
  if (++window_checks_ >= 30)
    stopTimer();
}

void ModulithEditor::resized() {
  if (!main_)
    return;
  main_->setBounds(getLocalBounds());
  if (sized_) {
    processor_.layout().width = getWidth();
    processor_.layout().height = getHeight();
  }
}

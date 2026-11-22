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

ModulithEditor::ModulithEditor(ModulithProcessor& processor) :
    juce::AudioProcessorEditor(processor), processor_(processor),
    context_(processor.host(), [&processor](int oversample) { processor.setOversampling(oversample); }) {
  context_.setLayout(&processor.layout());
  main_ = std::make_unique<modulith::ui2::MainEditor>(context_);
  addAndMakeVisible(*main_);
  setResizable(true, true);
  setResizeLimits(900, 600, 3000, 2000);
  const modulith::ui2::EditorLayout& layout = processor.layout();
  if (layout.width > 0 && layout.height > 0)
    setSize(juce::jlimit(900, 3000, layout.width), juce::jlimit(600, 2000, layout.height));
  else
    setSize(modulith::ui2::MainEditor::kDefaultWidth, modulith::ui2::MainEditor::kDefaultHeight);
  sized_ = true;
}

ModulithEditor::~ModulithEditor() = default;

void ModulithEditor::resized() {
  if (!main_)
    return;
  main_->setBounds(getLocalBounds());
  if (sized_) {
    processor_.layout().width = getWidth();
    processor_.layout().height = getHeight();
  }
}

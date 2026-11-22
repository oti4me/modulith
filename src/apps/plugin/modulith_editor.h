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

#pragma once

#include "main_editor.h"
#include "modulith_processor.h"

class ModulithEditor : public juce::AudioProcessorEditor, private juce::Timer {
  public:
    explicit ModulithEditor(ModulithProcessor& processor);
    ~ModulithEditor() override;
    void resized() override;
    void paint(juce::Graphics& g) override;
    void parentHierarchyChanged() override;

  private:
    void timerCallback() override;
    int window_checks_ = 0;
    ModulithProcessor& processor_;
    modulith::ui2::UiContext context_;
    std::unique_ptr<modulith::ui2::MainEditor> main_;
    bool sized_ = false; // the opening size is set; later sizes are the user's

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModulithEditor)
};

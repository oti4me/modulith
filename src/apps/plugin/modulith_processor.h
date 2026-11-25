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

// The Modulith plugin (VST3, AU, LV2, standalone) on engine v2. The host sees master volume,
// 16 macros and 128 automation slots (D-005); the state is the format 3 patch.
//
// Built a second time with MODULITH_FX=1 it is Modulith FX: the same engine as an effect, its
// lanes taking the plugin's input (an effect patch), with a window of its own.

#pragma once

#include "juce_ui.h"
#include "engine_host.h"
#include "preset_library.h"
#include "ui_common.h"

#include <array>
#include <memory>
#include <thread>

class ModulithProcessor : public juce::AudioProcessor, private juce::Timer {
  public:
    ModulithProcessor();
    ~ModulithProcessor() override;

    void prepareToPlay(double sample_rate, int samples_per_block) override;
    void releaseResources() override { }
    // Voice threads join the host's audio workgroup (Apple platforms).
    void audioWorkgroupContextChanged(const juce::AudioWorkgroup& workgroup) override { host_.setWorkgroup(workgroup); }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

#if MODULITH_FX
    const juce::String getName() const override { return "Modulith FX"; }
    bool acceptsMidi() const override { return false; }
    // Bypassed: the input, as late as the lanes would have made it.
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    // Reverbs and delays ring on after the input stops.
    double getTailLengthSeconds() const override;
#else
    const juce::String getName() const override { return "Modulith"; }
    bool acceptsMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 0.0; }
#endif
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override { }
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override { }

    void getStateInformation(juce::MemoryBlock& dest) override;
    void setStateInformation(const void* data, int size) override;

    modulith::patch::EngineHost& host() { return host_; }
    // How the editor is arranged: kept here so it survives the window, and saved with the project.
    modulith::ui2::EditorLayout& layout() { return layout_; }
    // The preset library: made, and read, when the plugin loads (on a thread of its own), so
    // the browser has its presets ready; the editor shares it.
    std::shared_ptr<modulith::patch::PresetLibrary> library() { return library_; }
    // Changing the oversampling prepares every node again, so audio is suspended briefly.
    void setOversampling(int oversample);
    // The master volume (the output level, saved with the project, not the patch), from the
    // editor: the host hears it, and a drag is one gesture for its automation.
    void setMasterVolume(float normalized);
    void masterVolumeGesture(bool starting);

  private:
    class HostParameter;

    void timerCallback() override;
    void reprepareIfNeeded();

    modulith::patch::EngineHost host_;
    modulith::ui2::EditorLayout layout_;
    std::vector<HostParameter*> parameters_;
    double sample_rate_ = 44100.0;
    bool prepared_ = false;
    std::shared_ptr<modulith::patch::PresetLibrary> library_;
    std::thread library_scan_;
#if MODULITH_FX
    std::vector<float> bypass_[2]; // the input while bypassed, for its delay
    int bypass_at_ = 0;
#endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModulithProcessor)
};

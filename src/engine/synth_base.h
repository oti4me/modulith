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

#include <array>

#include "juce_engine.h"
#include "concurrentqueue/concurrentqueue.h"
#include "line_generator.h"
#include "synth_constants.h"
#include "synth_types.h"
#include "midi_manager.h"
#include "tuning.h"
#include "wavetable_creator.h"

#include <atomic>
#include <set>
#include <string>

namespace modulith {
  class SoundEngine;
  struct Output;
  class StatusOutput;
  class StereoMemory;
  class Sample;
  class WaveFrame;
  class Wavetable;
}

class SynthGuiCallbacks;

class SynthBase : public MidiManager::Listener {
  public:
    static constexpr float kOutputWindowMinNote = 16.0f;
    static constexpr float kOutputWindowMaxNote = 128.0f;

    SynthBase();
    virtual ~SynthBase();

    void valueChanged(const std::string& name, modulith::mono_float value);
    void valueChangedThroughMidi(const std::string& name, modulith::mono_float value) override;
    void pitchWheelMidiChanged(modulith::mono_float value) override;
    void modWheelMidiChanged(modulith::mono_float value) override;
    void pitchWheelGuiChanged(modulith::mono_float value);
    void modWheelGuiChanged(modulith::mono_float value);
    void presetChangedThroughMidi(File preset) override;
    void valueChangedExternal(const std::string& name, modulith::mono_float value);
    void valueChangedInternal(const std::string& name, modulith::mono_float value);
    bool connectModulation(const std::string& source, const std::string& destination);
    // Makes sure at least `count` modulation connections are wired (grows the bank in chunks
    // of 64, up to kMaxModulationConnections). Message thread.
    void ensureModulationConnections(int count);
    void connectModulation(modulith::ModulationConnection* connection);
    void disconnectModulation(const std::string& source, const std::string& destination);
    void disconnectModulation(modulith::ModulationConnection* connection);
    void clearModulations();
    void forceShowModulation(const std::string& source, bool force);
    bool isModSourceEnabled(const std::string& source);
    int getNumModulations(const std::string& destination);
    int getConnectionIndex(const std::string& source, const std::string& destination);
    modulith::CircularQueue<modulith::ModulationConnection*> getModulationConnections() { return mod_connections_; }
    std::vector<modulith::ModulationConnection*> getSourceConnections(const std::string& source);
    bool isSourceConnected(const std::string& source);
    std::vector<modulith::ModulationConnection*> getDestinationConnections(const std::string& destination);

    const modulith::StatusOutput* getStatusOutput(const std::string& name);

    modulith::Wavetable* getWavetable(int index);
    WavetableCreator* getWavetableCreator(int index);
    modulith::Sample* getSample();
    LineGenerator* getLfoSource(int index);

    int getSampleRate();
    void initEngine();
    void loadTuningFile(const File& file);
    void loadInitPreset();
    bool loadFromFile(File preset, std::string& error);
    void renderAudioToFile(File file, float seconds, float bpm, std::vector<int> notes, bool render_images);
    void renderAudioForResynthesis(float* data, int samples, int note);
    bool saveToFile(File preset);
    bool saveToActiveFile();
    void clearActiveFile() { active_file_ = File(); }
    File getActiveFile() { return active_file_; }

    void setMpeEnabled(bool enabled);
    virtual void beginChangeGesture(const std::string& name) { }
    virtual void endChangeGesture(const std::string& name) { }
    virtual void setValueNotifyHost(const std::string& name, modulith::mono_float value) { }

    void armMidiLearn(const std::string& name);
    void cancelMidiLearn();
    void clearMidiLearn(const std::string& name);
    bool isMidiMapped(const std::string& name);

    void setAuthor(const String& author);
    void setComments(const String& comments);
    void setStyle(const String& comments);
    void setPresetName(const String& preset_name);
    void setMacroName(int index, const String& macro_name);
    String getAuthor();
    String getComments();
    String getStyle();
    String getPresetName();
    String getMacroName(int index);

    modulith::control_map& getControls() { return controls_; }
    modulith::SoundEngine* getEngine() { return engine_.get(); }

    // FX rack edits (S8/M1). Each pauses audio, edits the rack, resumes, then refreshes the
    // control map and the GUI. Removing an effect first disconnects modulations into it.
    // Return the new instance id / success ("" / false if the id is unknown or the rack
    // is full).
    // lane: "" or "master" for the master chain, else a lane id (S11).
    std::string addEffect(modulith::constants::Effect kind, const std::string& lane = "");
    std::string duplicateEffect(const std::string& id);
    bool removeEffect(const std::string& id);
    bool moveEffect(const std::string& id, int position);

    // Preset format v2 (S8): the effect rack as "modules" (id, type) and "lanes" (order).
    // applyEffectLayout() rebuilds the rack from a preset (classic nine when the preset has
    // no "modules", i.e. format 1) and refreshes controls; the caller pauses audio.
    void effectLayoutToJson(json& data);
    // The rack's instance ids in processing order. In legacy-order mode the order comes from
    // the effect_chain_order control directly: the rack decodes it on the audio thread, which
    // may not have run since a preset load.
    std::vector<std::string> effectOrderIds() const;

    // Effect lanes (S11): parallel chains beside the master chain ("lane_2", ...), each with
    // send / gain / mute. Removing a lane removes its effects (and modulations into them).
    std::string addLane();
    bool removeLane(const std::string& id);

    // Undo / redo of structural edits (S13): adding, removing, duplicating or moving an
    // effect, oscillator, modulator or lane. Each edit keeps a snapshot of the patch before it
    // (up to kMaxUndoSteps); undo / redo restore a snapshot. Loading a preset or Init clears
    // the history. Message thread.
    static constexpr int kMaxUndoSteps = 16;
    // Module presets / copy-paste (S13): one module's settings as JSON
    // ({ "modulith_module": 1, "type": "fx.reverb", "params": { "size": 0.5 }, "state": ... }).
    // moduleFromJson() applies them to a module of the same type (undoable).
    json moduleToJson(const std::string& id);
    bool moduleFromJson(const std::string& id, const json& data);

    bool canUndo() const { return !undo_stack_.empty(); }
    bool canRedo() const { return !redo_stack_.empty(); }
    bool undo();
    bool redo();
    void clearUndoHistory();
    std::vector<std::string> laneIds() const;
    std::string laneOfEffect(const std::string& effect_id) const; // "master", a lane id, or ""
    std::vector<std::string> laneEffectIds(const std::string& lane) const; // processing order

    // Dynamic generators (S10): wavetable oscillators beyond osc_1..3 ("osc_4", ...).
    // addOscillator() returns the new id ("" when all slots are used); removeOscillator()
    // takes an added oscillator out, disconnecting modulations into it. Message thread.
    std::string addOscillator();
    bool removeOscillator(const std::string& id);
    std::vector<std::string> oscillatorIds() const; // every oscillator, slot order
    // Preset v2: the "gen.wavetable" modules decide which added oscillators exist.
    void applyGeneratorLayout(const json& data);

    // Dynamic modulators (S12): kind "lfo", "env" or "random"; ids continue the classic
    // numbering ("lfo_9", "env_7", "random_5"). Removing one disconnects modulations from
    // it and into its parameters. Message thread.
    std::string addModulator(const std::string& kind);
    bool removeModulator(const std::string& id);
    std::vector<std::string> modulatorIds() const;
    void applyModulatorLayout(const json& data);

    // Host automation (S8 interim, until M2 automation slots): host parameters are the
    // classic parameter list. Returns the control a classic parameter currently drives: the
    // control itself, or for an effect parameter whose classic instance was removed, the same
    // parameter of the first remaining instance of that type ("chorus_mix" -> "chorus_2_mix");
    // "" if no instance of the type remains.
    std::string hostParameterTarget(const std::string& classic_name) const;

    // Automation slots (D-005): kNumAutomationSlots fixed host parameters, each driving one
    // control (or nothing). Assignments are saved in presets and cleared when the control
    // goes away (effect removed, preset without it). Message thread.
    bool assignAutomationSlot(int slot, const std::string& control_name);
    void clearAutomationSlot(int slot);
    const std::string& getAutomationSlot(int slot) const { return automation_slots_[slot]; }
    int findAutomationSlot(const std::string& control_name) const; // -1 if not assigned
    int firstFreeAutomationSlot() const; // -1 if all used
    void automationSlotsToJson(json& data) const;
    void automationSlotsFromJson(const json& data);
    void applyEffectLayout(const json& data);
    const modulith::ParameterRegistry& getParameterRegistry() const;
    MidiKeyboardState* getKeyboardState() { return keyboard_state_.get(); }
    const modulith::poly_float* getOscilloscopeMemory() { return oscilloscope_memory_; }
    const modulith::StereoMemory* getAudioMemory() { return audio_memory_.get(); }
    const modulith::StereoMemory* getEqualizerMemory();
    const modulith::StereoMemory* getEqualizerMemory(const std::string& id);
    modulith::ModulationConnectionBank& getModulationBank();
    void notifyOversamplingChanged();
    void checkOversampling();
    virtual const CriticalSection& getCriticalSection() = 0;
    virtual void pauseProcessing(bool pause) = 0;
    Tuning* getTuning() { return &tuning_; }

    // Message thread: show control changes made from other threads (MIDI learn, wheels,
    // host automation) in the GUI. Called by MidiManager's timer (S7).
    void drainGuiNotifications();


  protected:
    modulith::modulation_change createModulationChange(modulith::ModulationConnection* connection);
    bool isInvalidConnection(const modulith::modulation_change& change);
    virtual SynthGuiCallbacks* getGuiInterface() = 0;
    json saveToJson();
    bool loadFromJson(const json& state);
    modulith::ModulationConnection* getConnection(const std::string& source, const std::string& destination);

    inline bool getNextModulationChange(modulith::modulation_change& change) {
      return modulation_change_queue_.try_dequeue_non_interleaved(change);
    }

    inline void clearModulationQueue() {
      modulith::modulation_change change;
      while (modulation_change_queue_.try_dequeue_non_interleaved(change))
        ;
    }

    // One host audio callback: pending modulation changes, MIDI (from the host and the
    // on-screen keyboard), then the engine in kMaxBufferSize chunks, writing `channels`
    // channels of `buffer`. Shared by the plugin, the standalone app and the headless RT
    // check. `seconds_time` is the host transport time, advanced by the block length.
    void processHostBlock(AudioSampleBuffer* buffer, int channels, MidiBuffer& midi, int num_samples,
                          double sample_rate, double& seconds_time) MODULITH_NONBLOCKING;
    void processAudio(AudioSampleBuffer* buffer, int channels, int samples, int offset);
    void processAudioWithInput(AudioSampleBuffer* buffer, const modulith::poly_float* input_buffer, int channels,
                               int samples, int offset);
    void writeAudio(AudioSampleBuffer* buffer, int channels, int samples, int offset);
    void processMidi(MidiBuffer& buffer, int start_sample = 0, int end_sample = 0);
    void processKeyboardEvents(MidiBuffer& buffer, int num_samples);
    void processModulationChanges();
    void updateMemoryOutput(int samples, const modulith::poly_float* audio);

    std::unique_ptr<modulith::SoundEngine> engine_;
    std::unique_ptr<MidiManager> midi_manager_;
    std::unique_ptr<MidiKeyboardState> keyboard_state_;

    // One per oscillator slot (classic three plus added ones, S10).
    std::array<std::unique_ptr<WavetableCreator>, 16> wavetable_creators_;

    File active_file_;
    modulith::poly_float oscilloscope_memory_[2 * modulith::kOscilloscopeMemoryResolution];
    modulith::poly_float oscilloscope_memory_write_[2 * modulith::kOscilloscopeMemoryResolution];
    std::unique_ptr<modulith::StereoMemory> audio_memory_;
    modulith::mono_float last_played_note_;
    int last_num_pressed_;
    modulith::mono_float memory_reset_period_;
    modulith::mono_float memory_input_offset_;

    // Control changes made off the message thread, for the GUI: one atomic value and dirty
    // flag per control, set lock-free from any thread (audio, MIDI, host automation) and
    // drained by drainGuiNotifications(). Replaces a heap-allocated CallbackMessage per
    // change (S7). Built once in the constructor, after controls_ is filled.
    struct PendingGuiValue {
        std::atomic<modulith::mono_float> value{ 0.0f };
        std::atomic<bool> dirty{ false };
    };
    void notifyGui(const std::string& name, modulith::mono_float value);
    void buildGuiNotificationTable();

    // After a structural edit: refresh controls_ and everything keyed on it, then let
    // subclasses rebind (the plugin re-points its host parameters).
    void controlsChanged();
    virtual void onControlsChanged() { }
    // Called after any automation slot assignment changes (the plugin renames its slots).
    virtual void onAutomationSlotsChanged() { }
    void dropStaleAutomationSlots();
    std::map<std::string, int> gui_control_index_;
    std::vector<const std::string*> gui_control_names_;
    std::unique_ptr<PendingGuiValue[]> pending_gui_values_;
    int memory_index_;

    std::map<std::string, String> save_info_;
    modulith::control_map controls_;
    modulith::CircularQueue<modulith::ModulationConnection*> mod_connections_;
    moodycamel::ConcurrentQueue<modulith::control_change> value_change_queue_;
    moodycamel::ConcurrentQueue<modulith::modulation_change> modulation_change_queue_;
    Tuning tuning_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SynthBase)
  private:
    std::array<std::string, modulith::kNumAutomationSlots> automation_slots_;
    // Undo history (S13). recordEdit() snapshots the patch before an edit; finishEdit(false)
    // drops that snapshot when the edit did nothing.
    void recordEdit();
    void finishEdit(bool changed);
    bool restoreSnapshot(const json& snapshot);
    std::vector<json> undo_stack_;
    std::vector<json> redo_stack_;
    int suppress_undo_ = 0;
};

class HeadlessSynth : public SynthBase {
  public:
    virtual const CriticalSection& getCriticalSection() override { return critical_section_; }

    virtual void pauseProcessing(bool pause) override {
      if (pause)
        critical_section_.enter();
      else
        critical_section_.exit();
    }

  protected:
    virtual SynthGuiCallbacks* getGuiInterface() override { return nullptr; }

  private:
    CriticalSection critical_section_;
};

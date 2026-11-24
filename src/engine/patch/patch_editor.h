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

// Engine v2: every edit to a patch, with undo. Structural edits rebuild the graph (the
// engine crossfades the change); value edits go straight to the parameter slots.

#pragma once

#include "patch.h"
#include "patch_builder.h"

#include <deque>
#include <string>

namespace modulith::patch {
  class PatchEditor {
    public:
      static constexpr int kMaxUndoSteps = 64;

      explicit PatchEditor(PatchBuilder& builder);

      const Patch& patch() const { return patch_; }
      const std::string& lastError() const { return error_; }
      // Bumped by every change (structure or value), for observers that cache derived state.
      int revision() const { return revision_; }

      // ---- Whole patch (clears undo history) ----
      bool load(const Patch& patch);
      bool loadJson(const json& data);
      json saveJson() const { return toJson(patch_); }
      // A new patch: the synth's, or (an effect editor) the effect plugin's.
      bool reset() { return load(effect_ ? initEffectPatch() : initPatch()); }
      // Whether this editor holds effect patches (Modulith FX): set once, before the first reset.
      void setEffect(bool effect) { effect_ = effect; }
      bool effect() const { return effect_; }
      // The empty patch, chosen while playing: a sequencer that is switched on is kept, as a
      // preset chosen keeps it.
      bool resetSound() {
        Patch patch = effect_ ? initEffectPatch() : initPatch();
        if (patch_.sequencer.enabled)
          patch.sequencer = patch_.sequencer;
        return load(patch);
      }

      // ---- Structure ----
      // Each returns the new id, or "" on failure (lastError() says why).
      std::string addChain(const std::string& source_type = "gen.wavetable");
      std::string addSource(const std::string& chain_id, const std::string& type);
      std::string addInsert(const std::string& chain_id, const std::string& type, int index = -1);
      std::string addLane();
      // `container` is a lane id or "master".
      std::string addEffect(const std::string& container, const std::string& type, int index = -1);
      std::string addModulator(const std::string& type);
      std::string addRouting(const std::string& source, const std::string& target, float amount);

      bool removeChain(const std::string& chain_id);
      bool removeLane(const std::string& lane_id);
      // Removes every insert of a generator, or every generator, in one step.
      bool clearInserts(const std::string& chain_id);
      bool clearChains();
      // Removes every modulator (and the routings from them) in one step.
      bool clearModulators();
      // Removes every effect of a lane (or "master") in one step; routings into them go too.
      bool clearEffects(const std::string& container);
      // A source, insert, effect or modulator. Routings and references to it go too.
      bool removeModule(const std::string& module_id);
      bool removeRouting(const std::string& routing_id);
      // Moves a source to another chain, an insert within or between chains, or an effect
      // within or between lanes and the master.
      bool moveModule(const std::string& module_id, const std::string& container, int index);
      bool duplicateModule(const std::string& module_id);

      bool setEnabled(const std::string& module_id, bool enabled);
      bool rename(const std::string& id, const std::string& name);
      bool setChainLanes(const std::string& chain_id, const std::vector<std::string>& lanes);
      // Other chains whose sources also feed this one (before its inserts).
      bool setChainInputs(const std::string& chain_id, const std::vector<std::string>& inputs);
      bool setLaneOutput(const std::string& lane_id, const std::string& output);
      // slot: 0 = FM/RM A, 1 = B, 2 = sample.
      bool setFmSource(const std::string& oscillator_id, int slot, const std::string& source_id);
      // The other generators driving this one (see Drive). Changing only amounts is a value
      // edit; anything else rewires the graph.
      bool setDrives(const std::string& generator_id, const std::vector<Drive>& drives);
      bool setState(const std::string& module_id, const json& state);
      // Changes a module's type in place (a filter's model), keeping its id, name, wiring and
      // the values the new type shares.
      // `params` are set with the type, as one step (a filter's model and style together).
      bool setModuleType(const std::string& module_id, const std::string& type,
                         const std::map<std::string, float>& params = {});
      // Chooses an Airwindows effect for an "fx.airwindows" module: its number, and its
      // controls at that effect's own starting values, as one edit.
      bool setAirwindows(const std::string& module_id, int algorithm);
      // Copies another module's values and state (same type only), keeping id, name and wiring.
      bool pasteSettings(const std::string& module_id, const Module& source);
      bool setVoice(const VoiceSettings& voice);
      // The note sequencer's settings and steps.
      bool setSequencer(const Sequencer& sequencer);
      // A preset, chosen while playing: like loadJson, but a sequencer that is switched on is
      // kept (patterns, chords, settings), so the progression plays on in the new sound. With
      // the sequencer off, the preset's own comes in.
      bool loadPresetJson(const json& data);
      bool setAutomationSlot(int slot, const std::string& target);
      // MIDI learn. A parameter has at most one controller; a controller may drive several.
      bool setMidiMapping(int cc, const std::string& target);
      bool clearMidiMapping(const std::string& target);
      // The controller driving `target`, or -1.
      int midiMappingFor(const std::string& target) const;

      // ---- Values (no rebuild) ----
      bool setParam(const std::string& module_id, const std::string& param, float value);
      bool setRouting(const Routing& routing);
      bool setMacroName(int index, const std::string& name);
      // Name, author, comments and tags (one undo step).
      bool setInfo(const std::string& name, const std::string& author, const std::string& comments,
                   const std::vector<std::string>& tags);
      // A value the host automated: stored in the patch without an undo step.
      bool setParamFromHost(const std::string& module_id, const std::string& param, float value);

      // A drag records one undo step for all the value changes in between.
      void beginGesture();
      void endGesture();

      bool undo();
      bool redo();
      bool canUndo() const { return !undo_.empty(); }
      bool canRedo() const { return !redo_.empty(); }

      // Message-thread timer.
      void idle() { builder_.idle(); }

    private:
      bool effect_ = false;
      // Validates and builds `next`; on success it becomes the patch and the previous one goes
      // on the undo stack.
      bool commit(Patch next);
      void recordValueEdit();
      void clearMidiMappingQuietly(const std::string& target);
      bool fail(std::string message);
      // Removes routings, FM references and automation slots that point at missing ids.
      static void prune(Patch& patch);

      PatchBuilder& builder_;
      Patch patch_;
      std::deque<Patch> undo_;
      std::deque<Patch> redo_;
      bool in_gesture_ = false;
      bool gesture_recorded_ = false;
      std::string error_;
      int revision_ = 0;
  };
} // namespace modulith::patch

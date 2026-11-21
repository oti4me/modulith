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

#include "juce_ui.h"
#include "open_gl_image.h"
#include "synth_section.h"

#include <string>
#include <vector>

class ModulationButton;
class SynthBase;
namespace modulith {
  class SynthModule;
}

// The "MODULES" tab (S10, S12): modules added beyond the classic patch, i.e. wavetable
// oscillators (osc_4, ...) and modulators (lfo_9, env_7, random_5, ...). A list on the left
// (right-click a row to remove; "+ Add ..." rows at the end) and one panel per added module;
// modulator panels carry a drag-to-modulate button. Panels are matched to modules by id and
// engine module; a panel whose module went away is retired (hidden, unregistered, kept until
// the interface closes), like effect panels.
class GeneratorsInterface : public SynthSection {
  public:
    static constexpr int kExtraModulationMeters = 256;

    class Listener {
      public:
        virtual ~Listener() { }
        virtual void generatorSectionsAdded(const std::vector<SynthSection*>& sections) = 0;
        virtual void generatorSectionsRetired(const std::vector<SynthSection*>& sections) = 0;
        virtual void modulationSourcesAdded(const std::vector<ModulationButton*>& buttons) = 0;
        virtual void modulationSourcesRemoved(const std::vector<std::string>& names) = 0;
    };

    GeneratorsInterface(SynthBase* synth);
    virtual ~GeneratorsInterface();

    void paintBackground(Graphics& g) override;
    void paintChildrenShadows(Graphics& g) override { }
    void resized() override;
    void setAllValues(modulith::control_map& controls) override;
    void mouseDown(const MouseEvent& e) override;

    void initOpenGlComponents(OpenGlWrapper& open_gl) override;
    void renderOpenGlComponents(OpenGlWrapper& open_gl, bool animate) override;
    void destroyOpenGlComponents(OpenGlWrapper& open_gl) override;

    void syncWithSynth();
    void setRenderLock(CriticalSection* lock) { render_lock_ = lock; }
    Viewport* getViewport() { return &viewport_; }
    void addListener(Listener* listener) { listeners_.push_back(listener); }
    void redoBackgroundImage();

  private:
    struct Panel {
        std::string id;
        const modulith::SynthModule* module;
        std::unique_ptr<SynthSection> section;
        ModulationButton* button = nullptr; // modulators only
    };

    enum AddAction {
      kAddOscillator,
      kAddLfo,
      kAddEnvelope,
      kAddRandom,
      kNumAddActions
    };

    std::vector<std::string> currentIds() const;
    const modulith::SynthModule* moduleFor(const std::string& id) const;
    std::unique_ptr<SynthSection> createPanel(const std::string& id, ModulationButton*& button);

    Rectangle<int> listBounds() const;
    Rectangle<int> rowBounds(int row) const;
    void setPanelPositions();
    void add(AddAction action);
    void remove(const std::string& id);
    CriticalSection& renderLock() { return render_lock_ ? *render_lock_ : own_lock_; }

    SynthBase* synth_;
    std::vector<Listener*> listeners_;
    Viewport viewport_;
    std::unique_ptr<SynthSection> container_;
    OpenGlImage background_;
    CriticalSection own_lock_;
    CriticalSection* render_lock_;
    std::vector<Panel> panels_;
    std::vector<Panel> retired_panels_;
    std::unique_ptr<FileChooser> module_chooser_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GeneratorsInterface)
};

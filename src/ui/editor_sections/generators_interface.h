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

class SynthBase;
namespace modulith {
  class SynthModule;
}

// The "OSC+" tab (S10): wavetable oscillators added beyond osc_1..3. A list on the left
// ("Osc 4", ..., right-click to remove, "+ Add oscillator" at the end) and one oscillator
// panel per added oscillator. Panels are matched to oscillators by id and engine module;
// a panel whose oscillator went away is retired (hidden, unregistered, kept until the
// interface closes), like effect panels.
class GeneratorsInterface : public SynthSection {
  public:
    static constexpr int kExtraModulationMeters = 256;

    class Listener {
      public:
        virtual ~Listener() { }
        virtual void generatorSectionsAdded(const std::vector<SynthSection*>& sections) = 0;
        virtual void generatorSectionsRetired(const std::vector<SynthSection*>& sections) = 0;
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
    };

    Rectangle<int> listBounds() const;
    Rectangle<int> rowBounds(int row) const;
    void setPanelPositions();
    void addOscillator();
    void removeOscillator(const std::string& id);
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

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GeneratorsInterface)
};

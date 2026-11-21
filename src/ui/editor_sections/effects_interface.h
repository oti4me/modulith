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

#include "juce_ui.h"
#include "default_look_and_feel.h"
#include "drag_drop_effect_order.h"
#include "open_gl_image.h"
#include "open_gl_multi_quad.h"
#include "synth_constants.h"
#include "synth_section.h"

#include <string>
#include <vector>

class EffectsContainer;
class SynthBase;

namespace modulith {
  class SynthModule;
}

class EffectsViewport : public Viewport {
  public:
    class Listener {
      public:
        virtual ~Listener() { }
        virtual void effectsScrolled(int position) = 0;
    };

    void addListener(Listener* listener) { listeners_.push_back(listener); }
    void visibleAreaChanged(const Rectangle<int>& visible_area) override {
      for (Listener* listener : listeners_)
        listener->effectsScrolled(visible_area.getY());

      Viewport::visibleAreaChanged(visible_area);
    }

  private:
    std::vector<Listener*> listeners_;
};

// The effects tab (S8 dynamic FX rack): the rack list on the left and one panel per effect
// instance, both built from the engine's EffectRack. Add / duplicate / remove / reorder go
// through SynthBase, then syncWithRack() rebuilds the view. Panels are matched to instances
// by id and engine module; a panel whose instance left (or was rebuilt) is retired: hidden,
// unregistered, and kept until the interface is destroyed.
class EffectsInterface : public SynthSection,
                         public DragDropEffectOrder::Listener,
                         public ScrollBar::Listener,
                         EffectsViewport::Listener {
  public:
    // Modulation meter headroom for panels added at runtime (rotary and linear each).
    static constexpr int kExtraModulationMeters = 640;

    class Listener {
      public:
        virtual ~Listener() { }
        virtual void effectsMoved() = 0;
        // Sections created after construction: they need OpenGL initialisation and
        // modulation registration. Called with the render lock held.
        virtual void effectSectionsAdded(const std::vector<SynthSection*>& sections) { }
        // Panels retired: unregister their sliders. Called with the render lock held.
        virtual void effectSectionsRetired(const std::vector<SynthSection*>& sections) { }
    };

    EffectsInterface(SynthBase* synth, const modulith::output_map& mono_modulations);
    virtual ~EffectsInterface();

    void paintBackground(Graphics& g) override;
    void paintChildrenShadows(Graphics& g) override { }
    void resized() override;
    void redoBackgroundImage();
    void setAllValues(modulith::control_map& controls) override;

    // Rebuilds the list and panels from the engine's rack. Message thread.
    void syncWithRack();
    // The lock the whole interface renders under; structural changes take it.
    void setRenderLock(CriticalSection* lock) { render_lock_ = lock; }
    Viewport* getViewport() { return &viewport_; }

    void orderChanged(DragDropEffectOrder* order) override;
    void effectEnabledChanged(const std::string& id, bool enabled) override;
    void effectMoveRequested(const std::string& id, int position) override;
    void effectAddRequested(modulith::constants::Effect kind) override;
    void effectDuplicateRequested(const std::string& id) override;
    void effectRemoveRequested(const std::string& id) override;
    void laneMenuRequested(Point<int> position) override;
    void addEffectMenuItems(PopupItems& options, const std::string& id) override;
    void effectMenuResult(int result, const std::string& id) override;
    const std::string& currentLane() const { return current_lane_; }
    void selectLane(const std::string& lane);

    void setFocus() { grabKeyboardFocus(); }
    void setEffectPositions();

    void initOpenGlComponents(OpenGlWrapper& open_gl) override;
    void renderOpenGlComponents(OpenGlWrapper& open_gl, bool animate) override;
    void destroyOpenGlComponents(OpenGlWrapper& open_gl) override;

    void scrollBarMoved(ScrollBar* scroll_bar, double range_start) override;
    void setScrollBarRange();

    void addListener(Listener* listener) { listeners_.push_back(listener); }
    void effectsScrolled(int position) override {
      setScrollBarRange();
      scroll_bar_->setCurrentRange(position, viewport_.getHeight());

      for (Listener* listener : listeners_)
        listener->effectsMoved();
    }

  private:
    struct Panel {
        std::string id;
        modulith::constants::Effect kind;
        const modulith::SynthModule* module; // engine module the panel was built for
        std::unique_ptr<SynthSection> section;
    };

    struct RackEntry {
        std::string id;
        modulith::constants::Effect kind;
        const modulith::SynthModule* module;
    };

    std::vector<RackEntry> currentRack() const;
    std::vector<RackEntry> allInstances() const; // master and every lane
    Panel* findPanel(const std::string& id);
    std::unique_ptr<SynthSection> createSection(modulith::constants::Effect kind, const std::string& id,
                                                const modulith::output_map& mono_modulations);
    void rackEdited();
    CriticalSection& renderLock() { return render_lock_ ? *render_lock_ : open_gl_critical_section_; }

    std::vector<Listener*> listeners_;
    SynthBase* synth_;
    modulith::output_map initial_mono_modulations_; // used when there is no synth (tests)
    EffectsViewport viewport_;
    std::unique_ptr<EffectsContainer> container_;
    OpenGlImage background_;
    CriticalSection open_gl_critical_section_;
    CriticalSection* render_lock_;

    std::string current_lane_ = "master"; // S11: lane shown in the list and panels
    struct LanePanel {
        std::string id;
        const modulith::SynthModule* rack;
        std::unique_ptr<SynthSection> section;
    };
    std::vector<LanePanel> lane_panels_;
    std::vector<LanePanel> retired_lane_panels_;
    std::vector<Panel> panels_; // live panels, one per rack instance
    std::vector<Panel> retired_panels_; // hidden, never shown again
    std::unique_ptr<DragDropEffectOrder> effect_order_;
    std::unique_ptr<OpenGlScrollBar> scroll_bar_;
    std::unique_ptr<FileChooser> module_chooser_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EffectsInterface)
};

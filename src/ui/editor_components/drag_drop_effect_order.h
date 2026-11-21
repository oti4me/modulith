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
#include "synth_section.h"
#include "synth_constants.h"
#include "synth_button.h"
#include "synth_slider.h"
#include "open_gl_image_component.h"

#include <map>
#include <string>
#include <vector>

// Display text for an effect instance: "Chorus", "Chorus 2", ... (S8 dynamic FX rack).
std::string effectDisplayName(const std::string& id, modulith::constants::Effect kind);

class DraggableEffect : public SynthSection {
  public:
    class Listener {
      public:
        virtual ~Listener() { }
        virtual void effectEnabledChanged(DraggableEffect* effect, bool enabled) = 0;
    };

    DraggableEffect(const std::string& id, modulith::constants::Effect kind);
    void paint(Graphics& g) override;
    void paintBackground(Graphics& g) override { }

    void renderOpenGlComponents(OpenGlWrapper& open_gl, bool animate) override {
      SynthSection::renderOpenGlComponents(open_gl, animate);
    }

    void resized() override;
    void buttonClicked(Button* clicked_button) override;
    void addListener(Listener* listener) { listeners_.push_back(listener); }
    bool enabled() const { return enable_->getToggleState(); }
    const std::string& id() const { return id_; }
    modulith::constants::Effect kind() const { return kind_; }

    void hover(bool hover);

  private:
    std::string id_;
    modulith::constants::Effect kind_;
    std::string display_name_;
    Path icon_;
    bool hover_;
    std::unique_ptr<SynthButton> enable_;
    std::unique_ptr<OpenGlImageComponent> background_;
    std::vector<Listener*> listeners_;
};

// The effect rack as a vertical list (S8): one entry per effect instance in processing
// order, a power button each, drag to reorder, right-click to duplicate / remove / add, and a
// "+" slot at the end to add an effect. The list does not edit the rack itself; it asks its
// listeners, which edit the synth and then call setEffects() with the new rack.
class DragDropEffectOrder : public SynthSection, public DraggableEffect::Listener {
  public:
    static constexpr int kEffectPadding = 6;
    // Rows the list is laid out for: the classic nine plus the "+" slot. More instances
    // shrink the rows.
    static constexpr int kMinRows = modulith::constants::kNumEffects + 2; // + lane header + "+" slot

    struct Entry {
        std::string id;
        modulith::constants::Effect kind;
    };

    class Listener {
      public:
        virtual ~Listener() { }
        virtual void orderChanged(DragDropEffectOrder* order) = 0;
        virtual void effectEnabledChanged(const std::string& id, bool enabled) = 0;
        virtual void effectMoveRequested(const std::string& id, int position) = 0;
        virtual void effectAddRequested(modulith::constants::Effect kind) = 0;
        virtual void effectDuplicateRequested(const std::string& id) = 0;
        virtual void effectRemoveRequested(const std::string& id) = 0;
        virtual void laneMenuRequested(Point<int> position) { } // S11: header row clicked
        // Extra right-click items for an effect row (ids >= kExtraBase), and their results (S13).
        virtual void addEffectMenuItems(PopupItems& options, const std::string& id) { }
        virtual void effectMenuResult(int result, const std::string& id) { }
    };

    DragDropEffectOrder(String name);
    virtual ~DragDropEffectOrder();

    // Shows exactly `entries`, in order. Entries are matched to existing rows by id; rows are
    // created for new ids (returned, so the caller can initialise their OpenGL resources and
    // values) and hidden for ids that left. Rows are never deleted while the list exists.
    std::vector<SynthSection*> setEffects(const std::vector<Entry>& entries);

    void resized() override;
    void paintBackground(Graphics& g) override;

    void renderOpenGlComponents(OpenGlWrapper& open_gl, bool animate) override;
    void destroyOpenGlComponents(OpenGlWrapper& open_gl) override;

    void mouseMove(const MouseEvent& e) override;
    void mouseDown(const MouseEvent& e) override;
    void mouseDrag(const MouseEvent& e) override;
    void mouseUp(const MouseEvent& e) override;
    void mouseExit(const MouseEvent& e) override;

    void effectEnabledChanged(DraggableEffect* effect, bool enabled) override;

    void addListener(Listener* listener) { listeners_.push_back(listener); }

    // Header row naming the lane shown (S11).
    void setLaneLabel(const std::string& label) { lane_label_ = label; }

    int numEffects() const { return static_cast<int>(order_.size()); }
    const std::string& getEffectId(int position) const { return order_[position]->id(); }
    bool effectEnabled(int position) const { return order_[position]->enabled(); }

  private:
    enum MenuOptions {
      kDuplicate = 1,
      kRemove,
      kAddBase = 100
    };

  public:
    static constexpr int kExtraBase = 200; // listener items (addEffectMenuItems)

  private:
    // Row 0 is the lane header, rows 1.. the effects, then the "+" slot.
    int numRows() const { return std::max(kMinRows, numEffects() + 2); }
    int positionFromY(float y) const { return getRowFromY(y) - 1; }
    Rectangle<int> getHeaderBounds() const;
    int getRowY(int row) const;
    int getRowFromY(float y) const;
    Rectangle<int> getAddSlotBounds() const;
    void setStationaryEffectPosition(int position);
    void moveEffect(int start_position, int end_position);
    PopupItems addMenu() const;
    void handleMenu(int result, const std::string& id);

    std::vector<Listener*> listeners_;
    DraggableEffect* currently_dragged_;
    DraggableEffect* currently_hovered_;

    int drag_start_position_;
    int last_dragged_position_;
    int mouse_down_y_;
    int dragged_starting_y_;
    std::map<std::string, std::unique_ptr<DraggableEffect>> rows_; // every row ever shown, by id
    std::vector<DraggableEffect*> order_; // rows shown, in rack order
    std::vector<std::unique_ptr<DraggableEffect>> retired_rows_;
    std::string lane_label_ = "Master";

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DragDropEffectOrder)
};

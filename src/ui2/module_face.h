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

// Hand-made faces for module panels: each type's layout is a table in design units (the
// reference layout's pixels), scaled to the panel. A face places the panel's parameter
// controls in a style, adds displays (wavetable, sample, filter response, envelope, LFO
// shape, random trace, effect graphs) and tempo controls, and paints the section chrome:
// the side strip with the power dot and the vertical name, or the filter header. Parameters
// a face does not show stay reachable through the panel's "All Parameters...".

#pragma once

#include "param_control.h"

#include <map>
#include <memory>
#include <vector>

namespace modulith::ui2 {
  struct FaceSpec;

  // A modulator's side strip, which a folded modulator draws the same way at the same width:
  // every modulator's face is this tall in face units with a strip this wide, padded top and
  // bottom by this many pixels (as Face lays them out).
  struct ModulatorStrip {
      static constexpr float kWidth = 92.0f;
      static constexpr float kFaceHeight = 570.0f;
      static constexpr int kPadding = 5;
      explicit ModulatorStrip(int height) : scale(static_cast<float>(std::max(1, height - 2 * kPadding)) / kFaceHeight) { }
      float scale; // pixels per face unit
      float width() const { return kWidth * scale; }
      juce::Rectangle<float> at(float x, float y, float w, float h) const {
        return { x * scale, kPadding + y * scale, w * scale, h * scale };
      }
      juce::Rectangle<float> power() const { return at(kWidth * 0.5f - 18.0f, 16.0f, 36.0f, 36.0f); } // the on/off dot
      juce::Rectangle<float> handle() const { return at(kWidth * 0.5f - 25.0f, 74.0f, 50.0f, 50.0f); } // the modulation handle
      float titleTop() const { return 140.0f * scale + kPadding; } // the name reads up from below this
      static constexpr float kTitleFoot = 46.0f; // ... to this far above the remove button's room
      static constexpr float kRemoveFoot = 22.0f; // the remove button's room at the foot
      // The remove button: square, centred, a little above the foot.
      static juce::Rectangle<int> remove(float strip_width, int height) {
        int size = juce::jlimit(12, 18, static_cast<int>(strip_width) - 4);
        return { static_cast<int>(strip_width * 0.5f) - size / 2, height - size - 7, size, size };
      }
  };

  // What the face asks of its panel.
  struct FaceHost {
      std::function<void()> showModuleMenu;
      std::function<void()> showWaveMenu;
      std::function<void()> showShapeMenu;
      std::function<void(int)> stepBasicShape; // -1 / +1 through the preset shapes (an LFO: its library folder)
      std::function<void(juce::Component&)> showShapeBrowser; // an LFO's shape library, under `anchor`
      std::function<void()> editWavetable;
      std::function<void()> loadSample;
      std::function<void(int)> stepSample; // -1 / +1 through the sample library
      std::function<void()> showSampleMenu;
      // The granular generator's four sample slots: which one the display shows and loads into.
      std::function<int()> sampleSlot;
      std::function<void(int)> setSampleSlot;
      std::function<void(int)> stepFilterModel; // -1 / +1 through the filter models
      // A menu under `anchor`: the models, or (`styles`) the current model's styles.
      std::function<void(juce::Component& anchor, bool styles)> showFilterModels;
  };

  class Face {
    public:
      enum class Chrome {
        kNone,
        kSourceStrip, // oscillators and samplers: dot and vertical name on the left
        kEffectStrip, // effects: dot and vertical name in the effect colour
        kModulatorStrip, // modulators: title and modulation handle on the left
        kFilterHeader // filters: dot, name and model across the top
      };

      // Null when the type has no face (the panel keeps its generic grid).
      static std::unique_ptr<Face> create(UiContext& context, juce::Component& panel, const patch::Module& module,
                                          std::vector<ParamControl*> controls, FaceHost host);
      ~Face();

      Chrome chrome() const;
      // Height for a width (or width for a height) at the face's proportions.
      int heightForWidth(int width) const;
      // Gives the side strip a width in pixels (a generator's inserts take its sources' strip
      // width, whatever their own scale). 0 goes back to the face's own.
      void setStripPixels(float pixels) { strip_pixels_ = pixels; }
      // Room kept clear at the foot of the strip (for the panel's remove button).
      void setStripFoot(float pixels) { strip_foot_ = pixels; }
      // Off: no body colour of its own, so what it sits on (a generator's plate) shows through.
      void setFilled(bool filled) { filled_ = filled; }
      int widthForHeight(int height) const;
      // The side strip's width in pixels, as laid out.
      float stripWidth() const;

      // Places the controls, displays, power dot and modulation handle.
      void layout(juce::Rectangle<int> bounds, juce::Component* power, juce::Component* handle);
      void paint(juce::Graphics& g, const juce::String& name, bool enabled, const juce::String& meter);
      void refresh();
      // The animation tick: displays redraw when the live values they show have moved.
      void animate();
      // The chrome area (drag to move, right-click for the menu).
      bool inChrome(juce::Point<int> position) const;

    private:
      Face(UiContext& context, juce::Component& panel, const patch::Module& module, const FaceSpec& spec,
           std::vector<ParamControl*> controls, FaceHost host);
      juce::Rectangle<float> scaled(float x, float y, float w, float h) const;
      juce::Rectangle<float> stripArea() const;

      UiContext& context_;
      juce::Component& panel_;
      std::string module_id_;
      std::string type_;
      const FaceSpec& spec_;
      // Where an item goes instead of its place in the spec (an Airwindows effect's grid).
      std::map<std::string, juce::Rectangle<float>> placed_;
      FaceHost host_;
      juce::Colour colour_;
      std::map<std::string, ParamControl*> controls_;
      void nameAirwindows();
      int airwindows_shown_ = -1; // the effect the controls are named for
      std::vector<std::unique_ptr<juce::Component>> parts_; // displays and tempo controls, in spec order
      juce::Rectangle<int> bounds_;
      // Modulator strips: the source's level now, and a smoothed copy trailing it.
      bool source_live_ = false;
      float source_level_ = 0.0f;
      float source_smooth_ = 0.0f;
      float scale_x_ = 1.0f;
      float strip_foot_ = 0.0f;
      float strip_pixels_ = 0.0f; // the side strip's width when it is set from outside (0: by the face's scale)
      bool filled_ = true;
      float scale_y_ = 1.0f;
  };
} // namespace modulith::ui2

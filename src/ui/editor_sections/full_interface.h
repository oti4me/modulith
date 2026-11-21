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

#include "header_section.h"
#include "effects_interface.h"
#include "generators_interface.h"
#include "memory.h"
#include "modulation_matrix.h"
#include "open_gl_background.h"
#include "shaders.h"
#include "synth_section.h"
#include "wavetable_creator.h"

class AboutSection;
class BankExporter;
class BendSection;
class DeleteSection;
class ExtraModSection;
class HeaderSection;
class KeyboardInterface;
class MasterControlsInterface;
class ModulationInterface;
class ModulationManager;
class PortamentoSection;
class PresetBrowser;
class SaveSection;
class SynthesisInterface;
struct SynthGuiData;
class SynthSlider;
class WavetableEditSection;
class VoiceSection;

class FullInterface : public SynthSection,
                      public HeaderSection::Listener,
                      public EffectsInterface::Listener,
                      public GeneratorsInterface::Listener,
                      public ModulationMatrix::Listener,
                      public OpenGLRenderer,
                      DragAndDropContainer,
                      private Timer {
  public:
    static constexpr double kMinOpenGlVersion = 1.4;

    FullInterface(SynthGuiData* synth_gui_data);

    FullInterface();
    virtual ~FullInterface();

    void setOscilloscopeMemory(const modulith::poly_float* memory);
    void setAudioMemory(const modulith::StereoMemory* memory);

    void createModulationSliders(const modulith::output_map& mono_modulations,
                                 const modulith::output_map& poly_modulations);

    virtual void paintBackground(Graphics& g) override;
    void copySkinValues(const Skin& skin);
    void reloadSkin(const Skin& skin);

    void repaintChildBackground(SynthSection* child);
    void repaintSynthesisSection();
    void repaintOpenGlBackground(OpenGlComponent* component);
    void redoBackground();
    void checkShouldReposition(bool resize = true);

    // HiDPI scaling. The interface lays out its children in physical pixels
    // (logical size * display scale) and applies an AffineTransform of 1 / scale so it
    // still occupies its logical area in the parent. JUCE maps mouse, hit-testing and
    // drag-and-drop through the transform. Parents must size the interface with
    // setLogicalBounds() rather than setBounds().
    void setLogicalBounds(Rectangle<int> logical_bounds);
    Rectangle<int> getLogicalBounds() const { return logical_bounds_; }
    float getDisplayScaleFactor() const { return display_scale_; }
    void parentHierarchyChanged() override {
      SynthSection::parentHierarchyChanged();
      checkShouldReposition();
    }
    virtual void resized() override;
    void animate(bool animate) override;
    void reset() override;
    void setAllValues(modulith::control_map& controls) override;


    void setWavetableNames();

    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;

    void showAboutSection() override;
    void deleteRequested(File preset) override;
    void tabSelected(int index) override;
    void clearTemporaryTab(int current_tab) override;
    void setPresetBrowserVisibility(bool visible, int current_tab) override;
    void setBankExporterVisibility(bool visible, int current_tab) override;
    void bankImported() override;

    void effectsMoved() override;
    void effectSectionsAdded(const std::vector<SynthSection*>& sections) override;
    void effectSectionsRetired(const std::vector<SynthSection*>& sections) override;
    void generatorSectionsAdded(const std::vector<SynthSection*>& sections) override { effectSectionsAdded(sections); }
    void generatorSectionsRetired(const std::vector<SynthSection*>& sections) override {
      effectSectionsRetired(sections);
    }
    void modulationSourcesAdded(const std::vector<ModulationButton*>& buttons) override;
    void modulationSourcesRemoved(const std::vector<std::string>& names) override;
    void modulationsScrolled() override;

    void setFocus();
    void notifyChange();
    void notifyFresh();
    void externalPresetLoaded(const File& preset);
    void showFullScreenSection(SynthSection* full_screen);
    void showWavetableEditSection(int index);
    std::string getLastBrowsedWavetable(int index);
    std::string getWavetableName(int index);
    WavetableEditSection* wavetableEditor(int index);
    void hideWavetableEditSection();
    void loadWavetableFile(int index, const File& wavetable);
    void loadWavetable(int index, json& wavetable_data);
    void loadDefaultWavetable(int index);
    void resynthesizeToWavetable(int index);
    void saveWavetable(int index);
    void saveLfo(const json& data);
    json getWavetableJson(int index);
    bool loadAudioAsWavetable(int index, const String& name, InputStream* audio_stream,
                              WavetableCreator::AudioFileLoadStyle style);
    void popupBrowser(SynthSection* owner, Rectangle<int> bounds, std::vector<File> directories, String extensions,
                      std::string passthrough_name, std::string additional_folders_name);
    void popupBrowserUpdate(SynthSection* owner);
    void popupSelector(Component* source, Point<int> position, const PopupItems& options,
                       std::function<void(int)> callback, std::function<void()> cancel);
    void dualPopupSelector(Component* source, Point<int> position, int width, const PopupItems& options,
                           std::function<void(int)> callback);
    void popupDisplay(Component* source, const std::string& text, BubbleComponent::BubblePlacement placement,
                      bool primary);
    void hideDisplay(bool primary);
    void modulationChanged();
    void modulationValueChanged(int index);
    void openSaveDialog() {
      save_section_->setIsPreset(true);
      save_section_->setVisible(true);
    }
    void enableRedoBackground(bool enable) {
      enable_redo_background_ = enable;
      if (enable)
        resized();
    }

    float getResizingScale() const { return width_ * 1.0f / resized_width_; }
    int getPixelMultiple() const override { return pixel_multiple_; }
    void toggleOscillatorZoom(int index);
    void toggleFilter1Zoom();
    void toggleFilter2Zoom();

  private:
    bool wavetableEditorsInitialized() {
      for (int i = 0; i < modulith::kNumOscillators; ++i) {
        if (wavetable_edits_[i] == nullptr)
          return false;
      }
      return true;
    }

    std::map<std::string, SynthSlider*> slider_lookup_;
    std::map<std::string, Button*> button_lookup_;
    std::unique_ptr<ModulationManager> modulation_manager_;
    std::unique_ptr<ModulationMatrix> modulation_matrix_;

    std::unique_ptr<AboutSection> about_section_;
    std::unique_ptr<Component> standalone_settings_section_;

    std::unique_ptr<HeaderSection> header_;
    std::unique_ptr<SynthesisInterface> synthesis_interface_;
    std::unique_ptr<MasterControlsInterface> master_controls_interface_;
    std::unique_ptr<ModulationInterface> modulation_interface_;
    std::unique_ptr<ExtraModSection> extra_mod_section_;
    std::unique_ptr<EffectsInterface> effects_interface_;
    std::unique_ptr<GeneratorsInterface> generators_interface_; // "OSC+" tab (S10)
    std::unique_ptr<WavetableEditSection> wavetable_edits_[modulith::kNumOscillators];
    std::unique_ptr<KeyboardInterface> keyboard_interface_;
    std::unique_ptr<BendSection> bend_section_;
    std::unique_ptr<PortamentoSection> portamento_section_;
    std::unique_ptr<VoiceSection> voice_section_;
    std::unique_ptr<PresetBrowser> preset_browser_;
    std::unique_ptr<PopupBrowser> popup_browser_;
    std::unique_ptr<SinglePopupSelector> popup_selector_;
    std::unique_ptr<DualPopupSelector> dual_popup_selector_;
    std::unique_ptr<PopupDisplay> popup_display_1_;
    std::unique_ptr<PopupDisplay> popup_display_2_;
    std::unique_ptr<BankExporter> bank_exporter_;
    std::unique_ptr<SaveSection> save_section_;
    std::unique_ptr<DeleteSection> delete_section_;
    SynthSection* full_screen_section_;

    float computeDisplayScale() const;

    // Frame pacing (full_interface_open_gl.cpp).
    static constexpr int kActiveFps = 60;
    static constexpr int kIdleFps = 15;
    static constexpr double kActiveHoldMs = 1000.0;
    void timerCallback() override;
    void noteUiActivity();
    bool engineIsSounding() const;
    // Cmd/Ctrl+Z undoes a structural edit, Cmd/Ctrl+Shift+Z redoes it (S13).
    bool handleUndoKey(const KeyPress& key);
    void refreshModulationNames(); // matrix menus follow added / removed modules (S13)

    // Marks UI activity for any mouse or key event inside the interface.
    class ActivityListener : public MouseListener, public KeyListener {
      public:
        explicit ActivityListener(FullInterface& owner) : owner_(owner) { }
        void mouseMove(const MouseEvent&) override { owner_.noteUiActivity(); }
        void mouseDown(const MouseEvent&) override { owner_.noteUiActivity(); }
        void mouseDrag(const MouseEvent&) override { owner_.noteUiActivity(); }
        void mouseUp(const MouseEvent&) override { owner_.noteUiActivity(); }
        void mouseExit(const MouseEvent&) override { owner_.noteUiActivity(); }
        void mouseWheelMove(const MouseEvent&, const MouseWheelDetails&) override { owner_.noteUiActivity(); }
        bool keyPressed(const KeyPress& key, Component*) override {
          owner_.noteUiActivity();
          return owner_.handleUndoKey(key);
        }

      private:
        FullInterface& owner_;
    };

    ActivityListener activity_listener_{ *this };
    SynthBase* synth_ = nullptr;
    double last_activity_ms_ = 0.0;
    double last_frame_request_ms_ = 0.0;
    void captureSnapshotIfRequested();
    void applyLogicalBounds();

    Rectangle<int> logical_bounds_;
    bool applying_logical_bounds_;
    int width_;
    int resized_width_;
    float last_render_scale_;
    float display_scale_;
    int pixel_multiple_;
    bool setting_all_values_;
    bool unsupported_;
    bool animate_;
    bool enable_redo_background_;
    CriticalSection open_gl_critical_section_;
    // Sections created after the OpenGL context: initialised on the GL thread before the
    // next frame (guarded by open_gl_critical_section_).
    std::vector<SynthSection*> pending_open_gl_init_;
    std::vector<OpenGlComponent*> pending_open_gl_component_init_;
    OpenGLContext open_gl_context_;
    std::unique_ptr<Shaders> shaders_;
    OpenGlWrapper open_gl_;
    Image background_image_;
    OpenGlBackground background_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FullInterface)
};

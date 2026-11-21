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

// FullInterface, part 1 of 4: construction, skin, values, tabs, wavetable and LFO files,
// and modulation callbacks. Layout, OpenGL and popups are in
// full_interface_{layout,open_gl,popups}.cpp.

#include "full_interface.h"

#include "about_section.h"
#include "bank_exporter.h"
#include "bend_section.h"
#include "delete_section.h"
#include "extra_mod_section.h"
#include "skin.h"
#include "effects_interface.h"
#include "fonts.h"
#include "sound_engine.h"
#include "keyboard_interface.h"
#include "user_paths.h"
#include "master_controls_interface.h"
#include "modulation_interface.h"
#include "modulation_manager.h"
#include "modulation_matrix.h"
#include "modulation_meter.h"
#include "wavetable_edit_section.h"
#include "overlay.h"
#include "portamento_section.h"
#include "preset_browser.h"
#include "synthesis_interface.h"
#include "synth_gui_interface.h"
#include "text_look_and_feel.h"
#include "voice_section.h"

FullInterface::FullInterface(SynthGuiData* synth_data) :
    SynthSection("full_interface"), applying_logical_bounds_(false), width_(0), resized_width_(0),
    last_render_scale_(0.0f), display_scale_(1.0f), pixel_multiple_(1), setting_all_values_(false), unsupported_(false),
    animate_(true), enable_redo_background_(true), open_gl_(open_gl_context_) {
  synth_ = synth_data->synth;
  full_screen_section_ = nullptr;
  Skin default_skin;
  setSkinValues(default_skin, true);
  default_skin.copyValuesToLookAndFeel(DefaultLookAndFeel::instance());

  bool synth = synth_data->wavetable_creators[0];
  if (synth) {
    synthesis_interface_ =
        std::make_unique<SynthesisInterface>(synth_data->mono_modulations, synth_data->poly_modulations);

    for (int i = 0; i < modulith::kNumOscillators; ++i) {
      wavetable_edits_[i] = std::make_unique<WavetableEditSection>(i, synth_data->wavetable_creators[i]);
      addSubSection(wavetable_edits_[i].get());
      wavetable_edits_[i]->setVisible(false);
      wavetable_edits_[i]->setWaveFrameSlider(synthesis_interface_->getWaveFrameSlider(i));
    }

    addSubSection(synthesis_interface_.get());
  }

  effects_interface_ = std::make_unique<EffectsInterface>(synth_data->synth, synth_data->mono_modulations);
  effects_interface_->setRenderLock(&open_gl_critical_section_);
  addSubSection(effects_interface_.get());
  effects_interface_->setVisible(false);
  effects_interface_->addListener(this);

  if (synthesis_interface_) {
    generators_interface_ = std::make_unique<GeneratorsInterface>(synth_data->synth);
    generators_interface_->setRenderLock(&open_gl_critical_section_);
    addSubSection(generators_interface_.get());
    generators_interface_->setVisible(false);
    generators_interface_->addListener(this);
  }

  master_controls_interface_ =
      std::make_unique<MasterControlsInterface>(synth_data->mono_modulations, synth_data->poly_modulations, synth);
  addSubSection(master_controls_interface_.get());
  master_controls_interface_->setVisible(false);

  if (synthesis_interface_) {
    for (int i = 0; i < modulith::kNumOscillators; ++i)
      master_controls_interface_->passOscillatorSection(i, synthesis_interface_->getOscillatorSection(i));
  }

  header_ = std::make_unique<HeaderSection>();
  addSubSection(header_.get());
  header_->addListener(this);

  modulation_interface_ = std::make_unique<ModulationInterface>(synth_data);
  addSubSection(modulation_interface_.get());

  extra_mod_section_ = std::make_unique<ExtraModSection>("extra_mod_section", synth_data);
  addSubSection(extra_mod_section_.get());

  keyboard_interface_ = std::make_unique<KeyboardInterface>(synth_data->synth->getKeyboardState());
  addSubSection(keyboard_interface_.get());

  bend_section_ = std::make_unique<BendSection>("BEND");
  addSubSection(bend_section_.get());

  portamento_section_ = std::make_unique<PortamentoSection>("PORTAMENTO");
  addSubSection(portamento_section_.get());

  voice_section_ = std::make_unique<VoiceSection>("VOICE");
  addSubSection(voice_section_.get());

  modulation_matrix_ = std::make_unique<ModulationMatrix>(synth_data->modulation_sources, synth_data->mono_modulations);
  addSubSection(modulation_matrix_.get());
  modulation_matrix_->setVisible(false);
  modulation_matrix_->addListener(this);
  createModulationSliders(synth_data->mono_modulations, synth_data->poly_modulations);

  preset_browser_ = std::make_unique<PresetBrowser>();
  addSubSection(preset_browser_.get());
  preset_browser_->setVisible(false);

  popup_browser_ = std::make_unique<PopupBrowser>();
  addSubSection(popup_browser_.get());
  popup_browser_->setVisible(false);

  popup_selector_ = std::make_unique<SinglePopupSelector>();
  addSubSection(popup_selector_.get());
  popup_selector_->setVisible(false);
  popup_selector_->setAlwaysOnTop(true);
  popup_selector_->setWantsKeyboardFocus(true);

  dual_popup_selector_ = std::make_unique<DualPopupSelector>();
  addSubSection(dual_popup_selector_.get());
  dual_popup_selector_->setVisible(false);
  dual_popup_selector_->setAlwaysOnTop(true);
  dual_popup_selector_->setWantsKeyboardFocus(true);

  popup_display_1_ = std::make_unique<PopupDisplay>();
  addSubSection(popup_display_1_.get());
  popup_display_1_->setVisible(false);
  popup_display_1_->setAlwaysOnTop(true);
  popup_display_1_->setWantsKeyboardFocus(false);

  popup_display_2_ = std::make_unique<PopupDisplay>();
  addSubSection(popup_display_2_.get());
  popup_display_2_->setVisible(false);
  popup_display_2_->setAlwaysOnTop(true);
  popup_display_2_->setWantsKeyboardFocus(false);

  bank_exporter_ = std::make_unique<BankExporter>();
  addSubSection(bank_exporter_.get());
  bank_exporter_->setVisible(false);
  header_->setBankExporter(bank_exporter_.get());

  save_section_ = std::make_unique<SaveSection>("save_section");
  addSubSection(save_section_.get(), false);
  addChildComponent(save_section_.get());
  preset_browser_->setSaveSection(save_section_.get());
  header_->setSaveSection(save_section_.get());
  header_->setBrowser(preset_browser_.get());

  delete_section_ = std::make_unique<DeleteSection>("delete_section");
  addSubSection(delete_section_.get(), false);
  addChildComponent(delete_section_.get());
  preset_browser_->setDeleteSection(delete_section_.get());

  about_section_ = std::make_unique<AboutSection>("about");
  addSubSection(about_section_.get(), false);
  addChildComponent(about_section_.get());

  if (synthesis_interface_)
    synthesis_interface_->toFront(true);

  master_controls_interface_->toFront(true);
  effects_interface_->toFront(true);
  if (generators_interface_)
    generators_interface_->toFront(true);
  modulation_interface_->toFront(true);
  extra_mod_section_->toFront(true);
  keyboard_interface_->toFront(true);
  bend_section_->toFront(true);
  portamento_section_->toFront(true);
  voice_section_->toFront(true);
  modulation_manager_->toFront(false);
  preset_browser_->toFront(false);
  bank_exporter_->toFront(false);
  about_section_->toFront(true);
  save_section_->toFront(true);
  delete_section_->toFront(true);
  popup_browser_->toFront(true);
  popup_selector_->toFront(true);
  dual_popup_selector_->toFront(true);
  popup_display_1_->toFront(true);
  popup_display_2_->toFront(true);

  setAllValues(synth_data->controls);
  setOpaque(true);
  setSkinValues(default_skin, true);

  open_gl_context_.setContinuousRepainting(false); // frames are requested by timerCallback()
  open_gl_context_.setOpenGLVersionRequired(OpenGLContext::openGL3_2);
  // Vsync: render at most once per display refresh. With 0 the continuous-repaint loop
  // ran unthrottled (about 36% of a core with the window idle; S7/P2).
  open_gl_context_.setSwapInterval(1);
  open_gl_context_.setRenderer(this);
  open_gl_context_.setComponentPaintingEnabled(false);
  open_gl_context_.attachTo(*this);
  addMouseListener(&activity_listener_, true);
  addKeyListener(&activity_listener_);
  noteUiActivity();
  startTimerHz(kActiveFps);
}

FullInterface::FullInterface() :
    SynthSection("EMPTY"), applying_logical_bounds_(false), width_(0), resized_width_(0), last_render_scale_(0.0f),
    display_scale_(1.0f), pixel_multiple_(1), setting_all_values_(false), unsupported_(false), animate_(true),
    enable_redo_background_(true), full_screen_section_(nullptr), open_gl_(open_gl_context_) {
  Skin default_skin;
  setSkinValues(default_skin, true);

  open_gl_context_.setContinuousRepainting(false); // frames are requested by timerCallback()
  open_gl_context_.setOpenGLVersionRequired(OpenGLContext::openGL3_2);
  // Vsync: render at most once per display refresh. With 0 the continuous-repaint loop
  // ran unthrottled (about 36% of a core with the window idle; S7/P2).
  open_gl_context_.setSwapInterval(1);
  open_gl_context_.setRenderer(this);
  open_gl_context_.setComponentPaintingEnabled(false);
  open_gl_context_.attachTo(*this);
  addMouseListener(&activity_listener_, true);
  addKeyListener(&activity_listener_);
  noteUiActivity();
  startTimerHz(kActiveFps);

  reset();
  setOpaque(true);
}

FullInterface::~FullInterface() {
  stopTimer();
  removeMouseListener(&activity_listener_);
  removeKeyListener(&activity_listener_);
  open_gl_context_.detach();
  open_gl_context_.setRenderer(nullptr);
}

void FullInterface::copySkinValues(const Skin& skin) {
  ScopedLock open_gl_lock(open_gl_critical_section_);
  skin.copyValuesToLookAndFeel(DefaultLookAndFeel::instance());
  setSkinValues(skin, true);
}

void FullInterface::reloadSkin(const Skin& skin) {
  copySkinValues(skin);
  Rectangle<int> bounds = logical_bounds_;
  setLogicalBounds(Rectangle<int>(0, 0, bounds.getWidth() / 4, bounds.getHeight() / 4));
  setLogicalBounds(bounds);
}

void FullInterface::setOscilloscopeMemory(const modulith::poly_float* memory) {
  if (header_)
    header_->setOscilloscopeMemory(memory);
  if (master_controls_interface_)
    master_controls_interface_->setOscilloscopeMemory(memory);
}

void FullInterface::setAudioMemory(const modulith::StereoMemory* memory) {
  if (header_)
    header_->setAudioMemory(memory);
  if (master_controls_interface_)
    master_controls_interface_->setAudioMemory(memory);
}

void FullInterface::createModulationSliders(const modulith::output_map& mono_modulations,
                                            const modulith::output_map& poly_modulations) {
  std::map<std::string, SynthSlider*> all_sliders = getAllSliders();
  std::map<std::string, SynthSlider*> modulatable_sliders;

  for (auto& destination : mono_modulations) {
    if (all_sliders.count(destination.first))
      modulatable_sliders[destination.first] = all_sliders[destination.first];
  }

  std::map<Viewport*, int> extra_meter_capacity;
  if (effects_interface_)
    extra_meter_capacity[effects_interface_->getViewport()] = EffectsInterface::kExtraModulationMeters;
  if (generators_interface_)
    extra_meter_capacity[generators_interface_->getViewport()] = GeneratorsInterface::kExtraModulationMeters;
  modulation_manager_ = std::make_unique<ModulationManager>(getAllModulationButtons(), modulatable_sliders,
                                                            mono_modulations, poly_modulations, extra_meter_capacity);
  modulation_manager_->setOpaque(false);
  addSubSection(modulation_manager_.get());
}

void FullInterface::reset() {
  ScopedLock lock(open_gl_critical_section_);

  if (modulation_interface_)
    modulation_interface_->reset();

  setting_all_values_ = true;
  SynthSection::reset();
  modulationChanged();
  if (effects_interface_ && effects_interface_->isVisible())
    effects_interface_->redoBackgroundImage();
  if (generators_interface_ && generators_interface_->isVisible())
    generators_interface_->redoBackgroundImage();

  setWavetableNames();
  setting_all_values_ = false;
  repaintSynthesisSection();
}

void FullInterface::setAllValues(modulith::control_map& controls) {
  noteUiActivity();
  ScopedLock lock(open_gl_critical_section_);
  setting_all_values_ = true;
  SynthSection::setAllValues(controls);
  setting_all_values_ = false;
}

void FullInterface::setWavetableNames() {
  for (int i = 0; i < modulith::kNumOscillators; ++i) {
    if (wavetable_edits_[i])
      synthesis_interface_->setWavetableName(i, wavetable_edits_[i]->getName());
  }
}

void FullInterface::tabSelected(int index) {
  ScopedLock lock(open_gl_critical_section_);
  bool make_visible = !preset_browser_->isVisible() && !bank_exporter_->isVisible();

  if (synthesis_interface_)
    synthesis_interface_->setVisible(index == 0 && make_visible);

  effects_interface_->setVisible(index == 1 && make_visible);
  if (generators_interface_)
    generators_interface_->setVisible(index == 4 && make_visible);
  modulation_matrix_->setVisible(index == 2 && make_visible);
  master_controls_interface_->setVisible(index == 3 && make_visible);
  modulation_manager_->setModulationAmounts();
  modulation_manager_->resized();
  modulation_manager_->setVisibleMeterBounds();
  modulation_manager_->hideUnusedHoverModulations();
  redoBackground();
}

void FullInterface::clearTemporaryTab(int current_tab) {
  ScopedLock lock(open_gl_critical_section_);
  preset_browser_->setVisible(false);
  bank_exporter_->setVisible(false);
  modulation_interface_->setVisible(true);
  portamento_section_->setVisible(true);
  voice_section_->setVisible(true);
  tabSelected(current_tab);
}

void FullInterface::bankImported() {
  preset_browser_->loadPresets();
}

void FullInterface::effectsMoved() {
  modulation_manager_->setVisibleMeterBounds();
}

bool FullInterface::handleUndoKey(const KeyPress& key) {
  int code = key.getKeyCode();
  if (synth_ == nullptr || !key.getModifiers().isCommandDown() || (code != 'Z' && code != 'z'))
    return false;
  if (key.getModifiers().isShiftDown())
    return synth_->redo();
  return synth_->undo();
}

void FullInterface::refreshModulationNames() {
  if (modulation_matrix_ && synth_)
    modulation_matrix_->setModulationNames(synth_->getEngine()->getModulationSources(),
                                           synth_->getEngine()->getMonoModulations());
}

void FullInterface::effectSectionsAdded(const std::vector<SynthSection*>& sections) {
  ScopedLock lock(open_gl_critical_section_);
  refreshModulationNames();
  pending_open_gl_init_.insert(pending_open_gl_init_.end(), sections.begin(), sections.end());

  if (modulation_manager_ == nullptr || synth_ == nullptr)
    return;
  std::map<std::string, SynthSlider*> sliders;
  for (SynthSection* section : sections) {
    std::map<std::string, SynthSlider*> section_sliders = section->getAllSliders();
    sliders.insert(section_sliders.begin(), section_sliders.end());
  }
  modulation_manager_->addModulationDestinations(sliders, synth_->getEngine()->getMonoModulations(),
                                                 synth_->getEngine()->getPolyModulations());
  modulation_manager_->setVisibleMeterBounds();
}

void FullInterface::modulationSourcesAdded(const std::vector<ModulationButton*>& buttons) {
  ScopedLock lock(open_gl_critical_section_);
  if (modulation_manager_ == nullptr || synth_ == nullptr)
    return;
  for (ModulationButton* button : buttons) {
    std::string name = button->getName().toStdString();
    OpenGlComponent* component = modulation_manager_->addModulationSource(button, synth_->getStatusOutput(name));
    if (component)
      pending_open_gl_component_init_.push_back(component);
  }
  modulation_manager_->resized();
}

void FullInterface::modulationSourcesRemoved(const std::vector<std::string>& names) {
  ScopedLock lock(open_gl_critical_section_);
  if (modulation_manager_ == nullptr)
    return;
  for (const std::string& name : names)
    modulation_manager_->removeModulationSource(name);
}

void FullInterface::effectSectionsRetired(const std::vector<SynthSection*>& sections) {
  ScopedLock lock(open_gl_critical_section_);
  refreshModulationNames();
  if (modulation_manager_ == nullptr)
    return;
  for (SynthSection* section : sections)
    modulation_manager_->removeModulationDestinations(section->getAllSliders());
}

void FullInterface::modulationsScrolled() {
  modulation_manager_->setVisibleMeterBounds();
}

void FullInterface::setFocus() {
  if (synthesis_interface_ && synthesis_interface_->isShowing())
    synthesis_interface_->setFocus();
}

void FullInterface::notifyChange() {
  noteUiActivity();
  if (header_)
    header_->notifyChange();
}

void FullInterface::notifyFresh() {
  noteUiActivity();
  if (header_)
    header_->notifyFresh();
}

void FullInterface::externalPresetLoaded(const File& preset) {
  if (preset_browser_)
    preset_browser_->externalPresetLoaded(preset);
}

// Classic oscillators have a wavetable editor; added ones (S10) are driven through their
// WavetableCreator directly (no editor yet).
WavetableEditSection* FullInterface::wavetableEditor(int index) {
  if (index < 0 || index >= modulith::kNumOscillators)
    return nullptr;
  return wavetable_edits_[index].get();
}

std::string FullInterface::getLastBrowsedWavetable(int index) {
  WavetableEditSection* editor = wavetableEditor(index);
  return editor ? editor->getLastBrowsedWavetable() : std::string();
}

std::string FullInterface::getWavetableName(int index) {
  if (WavetableEditSection* editor = wavetableEditor(index))
    return editor->getName();
  WavetableCreator* creator = synth_ ? synth_->getWavetableCreator(index) : nullptr;
  return creator ? creator->getName() : std::string();
}

void FullInterface::loadWavetableFile(int index, const File& wavetable) {
  if (WavetableEditSection* editor = wavetableEditor(index)) {
    editor->loadFile(wavetable);
    return;
  }
  if (UserPaths::isJsonWavetable(wavetable)) {
    json data = json::parse(wavetable.loadFileAsString().toStdString(), nullptr, false);
    if (!data.is_discarded())
      loadWavetable(index, data);
  }
}

void FullInterface::loadWavetable(int index, json& wavetable_data) {
  if (WavetableEditSection* editor = wavetableEditor(index)) {
    editor->loadWavetable(wavetable_data);
    return;
  }
  WavetableCreator* creator = synth_ ? synth_->getWavetableCreator(index) : nullptr;
  if (creator == nullptr)
    return;
  synth_->pauseProcessing(true);
  creator->jsonToState(wavetable_data);
  creator->render();
  synth_->pauseProcessing(false);
}

void FullInterface::loadDefaultWavetable(int index) {
  if (WavetableEditSection* editor = wavetableEditor(index)) {
    editor->loadDefaultWavetable();
    return;
  }
  WavetableCreator* creator = synth_ ? synth_->getWavetableCreator(index) : nullptr;
  if (creator == nullptr)
    return;
  synth_->pauseProcessing(true);
  creator->init();
  creator->render();
  synth_->pauseProcessing(false);
}

void FullInterface::resynthesizeToWavetable(int index) {
  if (WavetableEditSection* editor = wavetableEditor(index))
    editor->resynthesizeToWavetable();
}

void FullInterface::saveWavetable(int index) {
  save_section_->setIsPreset(false);
  save_section_->setSaveBounds();
  save_section_->setFileExtension(modulith::kWavetableExtension);
  save_section_->setFileType("Wavetable");
  File destination = UserPaths::getUserWavetableDirectory();
  if (!destination.exists())
    destination.createDirectory();
  save_section_->setDirectory(destination);
  save_section_->setFileData(getWavetableJson(index));
  save_section_->setVisible(true);
}

void FullInterface::saveLfo(const json& data) {
  save_section_->setIsPreset(false);
  save_section_->setFileExtension(modulith::kLfoExtension);
  save_section_->setFileType("LFO");
  save_section_->setDirectory(UserPaths::getUserLfoDirectory());
  save_section_->setFileData(data);
  save_section_->setVisible(true);
}

json FullInterface::getWavetableJson(int index) {
  if (WavetableEditSection* editor = wavetableEditor(index))
    return editor->getWavetableJson();
  WavetableCreator* creator = synth_ ? synth_->getWavetableCreator(index) : nullptr;
  return creator ? creator->stateToJson() : json();
}

bool FullInterface::loadAudioAsWavetable(int index, const String& name, InputStream* audio_stream,
                                         WavetableCreator::AudioFileLoadStyle style) {
  if (WavetableEditSection* editor = wavetableEditor(index))
    return editor->loadAudioAsWavetable(name, audio_stream, style);

  delete audio_stream;
  return true;
}

void FullInterface::modulationChanged() {
  if (modulation_matrix_)
    modulation_matrix_->updateModulations();
  if (modulation_interface_)
    modulation_interface_->checkNumShown();
  if (modulation_manager_)
    modulation_manager_->reset();
}

void FullInterface::modulationValueChanged(int index) {
  if (modulation_matrix_)
    modulation_matrix_->updateModulationValue(index);
  if (modulation_manager_)
    modulation_manager_->setModulationAmounts();
}

void FullInterface::toggleOscillatorZoom(int index) {
  if (index >= modulith::kNumOscillators)
    return; // added oscillators live in their own tab
  if (full_screen_section_)
    showFullScreenSection(nullptr);
  else
    showFullScreenSection(synthesis_interface_->getOscillatorSection(index));
}

void FullInterface::toggleFilter1Zoom() {
  if (full_screen_section_)
    showFullScreenSection(nullptr);
  else
    showFullScreenSection(synthesis_interface_->getFilterSection1());
}

void FullInterface::toggleFilter2Zoom() {
  if (full_screen_section_)
    showFullScreenSection(nullptr);
  else
    showFullScreenSection(synthesis_interface_->getFilterSection2());
}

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

// Renders the engine v2 editor off-screen to a PNG, for reviewing the UI without a display:
//   modulith-ui-snapshot <out.png> [patch.modulith] [--browser <preset folder>] [--wavetable]
// Without a patch it builds a demo patch (two generators with inserts, two lanes, master
// effects, modulators and routings) through the patch editor. Also a smoke test: it
// exercises every panel type's construction, layout and painting.

#include "line_generator.h"
#include "fm6_voice.h"
#include "fm6_drawer.h"
#include "main_editor.h"
#include "node_library.h"
#include "synth_parameters.h"
#include "ui_common.h"
#include "module_panel.h"
#include "shape_browser.h"
#include "chord_edit.h"
#include "wavetable_component_factory.h"
#include "wavetable_group.h"

#include <cstdlib>
#include <iostream>

int main(int argc, char* argv[]) {
  juce::ScopedJuceInitialiser_GUI gui;
  juce::StringArray args;
  for (int i = 1; i < argc; ++i)
    args.add(argv[i]);
  juce::File browser_root;
  int browser_flag = args.indexOf("--browser");
  if (browser_flag >= 0 && browser_flag + 1 < args.size()) {
    browser_root = juce::File::getCurrentWorkingDirectory().getChildFile(args[browser_flag + 1]);
    args.removeRange(browser_flag, 2);
  }
  bool wavetable_editor = args.contains("--wavetable");
  args.removeString("--wavetable");
  bool gallery = args.contains("--gallery");
  args.removeString("--gallery");
  bool macros2 = args.contains("--macros2");
  args.removeString("--macros2");
  bool matrix = args.contains("--matrix");
  args.removeString("--matrix");
  bool advanced = args.contains("--advanced");
  args.removeString("--advanced");
  bool play = args.contains("--play");
  args.removeString("--play");
  bool menu_look = args.contains("--menu");
  args.removeString("--menu");
  // The first generator reduced to its caption.
  bool collapse_first = args.contains("--collapsed");
  args.removeString("--collapsed");
  // "--folded-insert": the first generator gets a second insert and its first is folded to its strip.
  bool folded_insert = args.contains("--folded-insert");
  args.removeString("--folded-insert");
  bool envelope_drawer = args.contains("--envelope");
  args.removeString("--envelope");
  bool disabled = args.contains("--disabled");
  args.removeString("--disabled");
  // "--theme <name>": one of the built-in themes.
  int theme_flag = args.indexOf("--theme");
  if (theme_flag >= 0 && theme_flag + 1 < args.size()) {
    for (const modulith::ui2::Theme& theme : modulith::ui2::builtInThemes()) {
      if (!juce::String(theme.name).equalsIgnoreCase(args[theme_flag + 1]))
        continue;
      if (!theme.well && !theme.caps) {
        modulith::ui2::setActiveTheme(theme);
        continue;
      }
      // A two-tone theme is written to a theme file and read back first: its surfaces and
      // finishes must survive, and the snapshot is drawn from the copy.
      modulith::ui2::Theme again;
      bool ok = modulith::ui2::themeFromJson(nlohmann::json::parse(modulith::ui2::themeToJson(theme).dump()), again);
      ok = ok && again.well && again.caps && again.well->body == theme.well->body && again.caps->text == theme.caps->text &&
           again.well->accents == theme.well->accents && again.knob_rim == theme.knob_rim &&
           again.inset_displays == theme.inset_displays && again.condensed_labels == theme.condensed_labels &&
           again.body == theme.body;
      std::printf("two-tone theme file round trip: %s\n", ok ? "ok" : "FAILED");
      if (!ok)
        return 1;
      modulith::ui2::setActiveTheme(again);
    }
    args.removeRange(theme_flag, 2);
  }
  // "--skin <file>": a theme made from a skin file, by the importer; it is also written
  // out and read back, so the theme file format is exercised.
  int skin_flag = args.indexOf("--skin");
  if (skin_flag >= 0 && skin_flag + 1 < args.size()) {
    juce::File file = juce::File::getCurrentWorkingDirectory().getChildFile(args[skin_flag + 1]);
    modulith::ui2::Theme theme, again;
    bool ok = modulith::ui2::themeFromSkin(nlohmann::json::parse(file.loadFileAsString().toStdString()), "Imported", theme);
    ok = ok && modulith::ui2::themeFromJson(nlohmann::json::parse(modulith::ui2::themeToJson(theme).dump()), again);
    ok = ok && again.body == theme.body && again.accents == theme.accents && again.name == theme.name;
    std::printf("skin import and theme file round trip: %s\n", ok ? "ok" : "FAILED");
    if (ok)
      modulith::ui2::setActiveTheme(again);
    args.removeRange(skin_flag, 2);
  }
  bool airwindows = args.contains("--airwindows");
  args.removeString("--airwindows");
  // "--extras <n>": the further lane effects, four at a time from the n-th.
  int extras_flag = args.indexOf("--extras");
  int extras_from = -1;
  if (extras_flag >= 0 && extras_flag + 1 < args.size()) {
    extras_from = args[extras_flag + 1].getIntValue();
    args.removeRange(extras_flag, 2);
  }
  // "--filter <model> <style>": the first generator's filter insert as that model and style.
  std::string filter_model;
  int filter_style = 0;
  int filter_flag = args.indexOf("--filter");
  if (filter_flag >= 0 && filter_flag + 2 < args.size()) {
    filter_model = args[filter_flag + 1].toStdString();
    filter_style = args[filter_flag + 2].getIntValue();
    args.removeRange(filter_flag, 3);
  }
  // The first oscillator's level modulated four ways, with its menu open.
  bool control_menu = args.contains("--controlmenu");
  args.removeString("--controlmenu");
  // The first modulator's destinations menu open (what it modulates).
  bool source_menu = args.contains("--sourcemenu");
  args.removeString("--sourcemenu");
  // A limiter (pushed, so it works) and an Airwindows effect in the first lane.
  bool limiter = args.contains("--limiter");
  args.removeString("--limiter");
  // A Table Shaper and a Table Filter in the first lane, and a Table Shaper on the first generator.
  bool table_effects = args.contains("--tablefx");
  args.removeString("--tablefx");
  // "--fx": Modulith FX's window, with two lanes and the master filled.
  bool fx = args.contains("--fx");
  args.removeString("--fx");
  // The sequencer page, with three lanes of different lengths; one modulates the level.
  bool sequencer = args.contains("--sequencer");
  args.removeString("--sequencer");
  // "--dialog": a dialog, a tooltip and toggles as the editor's look draws them.
  bool dialog = args.contains("--dialog");
  args.removeString("--dialog");
  // "--shapes": the first LFO's shape browser, compact and full, side by side.
  bool shapes = args.contains("--shapes");
  args.removeString("--shapes");
  // "--tables": the first oscillator's wavetable browser, compact and full.
  bool tables = args.contains("--tables");
  args.removeString("--tables");
  // "--tall": a taller window, so a page that scrolls is seen whole.
  bool tall = args.contains("--tall");
  args.removeString("--tall");
  // With --sequencer: its sections scrolled (the settings and the rows, each its own way).
  bool scrolled = args.contains("--scrolled");
  args.removeString("--scrolled");
  // The modulator section as its thin bar.
  bool fold_modulators = args.contains("--foldmodulators");
  args.removeString("--foldmodulators");
  // With --sequencer: the page opened large.
  bool sequencer_large = args.contains("--large");
  // With --large: at the largest size (200%).
  bool largest = args.contains("--largest");
  args.removeString("--largest");
  if (largest)
    sequencer_large = true;
  // With --sequencer: as an arpeggiator, latched.
  bool arp = args.contains("--arp");
  args.removeString("--arp");
  // With --sequencer: in Chords mode, strummed, with the second chord's panel open.
  bool chord_mode = args.contains("--chords");
  args.removeString("--chords");
  bool chromatic = args.contains("--chromatic");
  args.removeString("--chromatic");
  // With --chords: the piano roll (Advanced), the second chord's notes placed by hand.
  bool roll = args.contains("--roll");
  args.removeString("--roll");
  // With --roll: the roll's editing shown: a strum, an arpeggio, a rhythm, a note less
  // likely, the third chord's notes picked and the lane showing chance.
  // With --sequencer: the settings column folded to a strip.
  bool fold_settings = args.contains("--foldsettings");
  args.removeString("--foldsettings");
  bool roll_edit = args.contains("--rolledit");
  args.removeString("--rolledit");
  if (roll_edit)
    roll = true;
  // With --sequencer: stay on the Synth page (the lanes as strips in the modulator row).
  bool lanes_on_synth = args.contains("--synth");
  args.removeString("--synth");
  args.removeString("--large");
  bool filter_block = args.contains("--filterblock");
  args.removeString("--filterblock");
  bool unison = args.contains("--unison");
  args.removeString("--unison");
  bool generators = args.contains("--generators");
  args.removeString("--generators");
  bool generators3 = args.contains("--generators3");
  args.removeString("--generators3");
  // "--fm6": a six-operator generator with a voice of our own (three stacked pairs).
  bool fm6_face = args.contains("--fm6");
  args.removeString("--fm6");
  bool generators2 = args.contains("--generators2");
  args.removeString("--generators2");
  bool reopen = args.contains("--reopen");
  args.removeString("--reopen");
  // "--parse": every parameter's display text types back in as the same value (issue #3).
  if (args.contains("--parse")) {
    int checked = 0;
    int failed = 0;
    for (const modulith::graph::NodeType* type : modulith::graph::allNodeTypes()) {
      for (const modulith::graph::ParamSpec& spec : type->params) {
        for (int step = 0; step <= 8; ++step) {
          float value = step == 8 ? spec.default_value : spec.min + (spec.max - spec.min) * step / 7.0f;
          if (spec.details && spec.details->value_scale == modulith::ValueDetails::kIndexed)
            value = std::round(value);
          juce::String shown = modulith::ui2::formatValue(spec, value);
          float typed = 0.0f;
          bool parsed = modulith::ui2::parseValue(spec, shown, typed);
          ++checked;
          // Read back, it shows the same (or, at a rounding boundary such as 9.999 / 10.0,
          // the same number to within 0.1%).
          juce::String again = parsed ? modulith::ui2::formatValue(spec, typed) : juce::String();
          double a = shown.getDoubleValue(), b = again.getDoubleValue();
          bool same = again == shown || (again.containsAnyOf("0123456789") && std::abs(a - b) <= 1e-3 * std::max(1.0, std::abs(a)));
          if (!parsed || !same) {
            if (++failed <= 20)
              std::cerr << type->id << "." << spec.name << ": \"" << shown << "\" reads back as \""
                        << (parsed ? modulith::ui2::formatValue(spec, typed) : juce::String("nothing")) << "\"\n";
          }
        }
      }
    }
    std::cout << checked << " values typed back, " << failed << " differed\n";
    return failed == 0 ? 0 : 1;
  }
  bool drop = args.contains("--drop");
  args.removeString("--drop");
  if (args.isEmpty()) {
    std::cerr << "usage: modulith-ui-snapshot <out.png> [patch.modulith] [--browser <preset folder>]\n";
    return 2;
  }

  modulith::patch::EngineHost host;
  modulith::patch::PatchEditor& editor = host.editor();
  if (fx) {
    editor.setEffect(true);
    editor.reset();
    std::string a = editor.patch().lanes[0].id;
    for (const char* type : { "fx.compressor", "fx.distortion", "fx.delay", "fx.reverb", "fx.flanger", "fx.phaser" })
      editor.addEffect(a, type);
    std::string b = editor.addLane();
    editor.setParam(modulith::patch::sendId(b), "gain", 0.35f);
    editor.addEffect(b, "fx.tablefilter");
    editor.addEffect(b, "fx.chorus");
    editor.addEffect(modulith::patch::kMasterId, "fx.eq");
    editor.addEffect(modulith::patch::kMasterId, "fx.limiter");
    editor.setParam(modulith::patch::kMixId, "mix", 0.8f);
    editor.addModulator("mod.lfo.global");
    editor.addModulator("mod.random.global");
    editor.setInfo("Pump & Haze", "", "", {});
  }
  else if (args.size() > 1) {
    juce::File file(juce::File::getCurrentWorkingDirectory().getChildFile(args[1]));
    if (!editor.loadJson(json::parse(file.loadFileAsString().toStdString()))) {
      std::cerr << "patch rejected: " << editor.lastError() << "\n";
      return 1;
    }
  }
  else {
    editor.reset();
    const auto& patch = editor.patch();
    std::string chain = patch.chains[0].id;
    std::string osc = patch.chains[0].sources[0].id;
    std::string filter = editor.addInsert(chain, "filter.ladder");
    std::string second = editor.addChain("gen.wavetable");
    editor.addSource(second, "gen.sampler");
    editor.addInsert(second, "insert.distortion");
    std::string lane = editor.addLane();
    editor.addEffect(patch.lanes[0].id, "fx.chorus");
    editor.addEffect(lane, "fx.reverb");
    editor.setChainLanes(second, { lane });
    editor.addEffect(modulith::patch::kMasterId, "fx.compressor");
    std::string lfo = editor.addModulator("mod.lfo");
    editor.addModulator("mod.random.global");
    editor.addRouting(lfo, filter + ".cutoff", 0.4f);
    editor.addRouting("voice.velocity", osc + ".wave_frame", 0.3f);
    if (gallery) {
      // Every face: all effects in the first lane, a sampler, a second filter, random.
      editor.addSource(chain, "gen.sampler");
      editor.addInsert(chain, "filter.comb");
      editor.addInsert(chain, "insert.eq");
      for (const char* type : { "fx.compressor", "fx.delay", "fx.flanger", "fx.phaser", "fx.distortion", "fx.eq",
                                "fx.reverb", "fx.filter.ladder" })
        editor.addEffect(patch.lanes[0].id, type);
      editor.addModulator("mod.random");
    }
  }
  if (generators2) {
    // The five parameter-only generators, each moved off its defaults so the displays show.
    std::string chain = editor.addChain("gen.string");
    std::string fm = editor.addSource(chain, "gen.fm");
    editor.setParam(fm, "m2_amount", 0.3f);
    std::string sine = editor.addSource(chain, "gen.sine");
    editor.setParam(sine, "shape", 1.0f);
    editor.setParam(sine, "feedback", 0.4f);
    std::string alias = editor.addSource(chain, "gen.alias");
    editor.setParam(alias, "bitcrush", 0.6f);
    std::string modal = editor.addSource(chain, "gen.modal");
    editor.setDrives(sine, { { fm, 0, 0.45f }, { modal, 2, 0.2f } });
    std::string sampler = editor.addSource(chain, "gen.sampler");
    editor.setParam(sampler, "start", 0.1f);
    editor.setParam(sampler, "loop_start", 0.35f);
    editor.setParam(sampler, "loop_end", 0.8f);
    editor.setParam(sampler, "crossfade", 0.6f);
  }
  if (generators3) {
    std::string chain = editor.addChain("gen.grain");
    {
      std::string grain = editor.patch().findChain(chain)->sources[0].id;
      editor.setParam(grain, "loop", 1.0f);
      editor.setParam(grain, "loop_start", 0.2f);
      editor.setParam(grain, "loop_end", 0.7f);
    }
    std::string harmonic = editor.addSource(chain, "gen.harmonic");
    editor.setParam(harmonic, "tilt", -0.3f);
    editor.setParam(harmonic, "morph", 0.4f);
    editor.addSource(chain, "gen.multi");
    std::string spectral = editor.addSource(chain, "gen.spectral");
    editor.setParam(spectral, "position", 0.3f);
    editor.addSource(chain, "gen.input");
    std::string twist = editor.addSource(chain, "gen.twist");
    editor.setParam(twist, "model", 2.0f);
    editor.setParam(twist, "timbre", 0.7f);
  }
  std::string fm6_id;
  if (fm6_face) {
    std::string chain = editor.addChain("gen.fm6");
    std::string fm = editor.patch().findChain(chain)->sources[0].id;
    fm6_id = fm;
    modulith::patch::Fm6Voice voice = modulith::fm6::initVoice();
    voice[134] = 4; // algorithm 5
    voice[135] = 5;
    auto set = [&voice](int n, int field, int value) { voice[static_cast<size_t>((6 - n) * 21 + field)] = static_cast<uint8_t>(value); };
    int levels[7] = { 0, 99, 72, 90, 58, 86, 64 };
    int coarse[7] = { 0, 1, 14, 1, 1, 1, 3 };
    for (int n = 1; n <= 6; ++n) {
      set(n, 16, levels[n]);
      set(n, 18, coarse[n]);
      set(n, 1, 30 + n * 5);
      set(n, 6, n % 2 ? 0 : 40);
      set(n, 3, 55);
    }
    set(3, 20, 9);
    set(5, 17, 1);
    set(5, 18, 2);
    set(5, 19, 50);
    voice[155] = 0x3f & ~(1u << 0);
    modulith::patch::setFm6VoiceName(voice, "BELL TINE");
    editor.setState(fm, modulith::patch::fm6VoiceToState(voice));
  }
  if (generators) {
    // The newer generator types, set as the design shows them.
    std::string chain = editor.addChain("gen.analog");
    const modulith::patch::Chain* added = editor.patch().findChain(chain);
    std::string analog = added->sources[0].id;
    editor.setParam(analog, "shape", 2.0f);
    editor.setParam(analog, "sync", 0.25f);
    editor.setParam(analog, "sub_level", 0.4f);
    std::string noise = editor.addSource(chain, "gen.noise");
    editor.setParam(noise, "colour", -0.5f);
  }
  host.prepare(48000.0);
  host.idle();

  modulith::ui2::UiContext context(host, [&host](int) { });
  context.setEffectPlugin(fx);
  // "--fm6" with MODULITH_SNAPSHOT_FM6_TAB (0..5 an operator, 6 LFO, 7 pitch envelope, 8 voice):
  // its drawer open on that tab.
  if (!fm6_id.empty() && std::getenv("MODULITH_SNAPSHOT_FM6_TAB"))
    context.layout().fm_drawers[fm6_id] = std::atoi(std::getenv("MODULITH_SNAPSHOT_FM6_TAB"));
  if (fx && editor.patch().lanes[0].effects.size() > 2)
    context.layout().selected_effect = editor.patch().lanes[0].effects[2].id; // the delay, picked
  if (browser_root != juce::File())
    context.setLibraryRoot(browser_root);
  // MODULITH_SNAPSHOT_KEYS: the keyboard "hidden", "below" or "above" the modulators (this run
  // only); otherwise above, whatever the saved preference.
  {
    juce::String keys = std::getenv("MODULITH_SNAPSHOT_KEYS") ? std::getenv("MODULITH_SNAPSHOT_KEYS") : "above";
    modulith::ui2::setInterfacePreference(modulith::ui2::MainEditor::kKeyboardShown, keys != "hidden", false);
    modulith::ui2::setInterfacePreference(modulith::ui2::MainEditor::kKeyboardBelow, keys == "below", false);
  }
  // MODULITH_SNAPSHOT_FOLD: preset folders folded in the browser, separated by commas.
  if (const char* folds = std::getenv("MODULITH_SNAPSHOT_FOLD"))
    for (const juce::String& fold : juce::StringArray::fromTokens(folds, ",", ""))
      context.layout().folded_preset_folders.insert(fold.toStdString());
  if (reopen) {
    // An editor is opened, arranged and closed; the one below must come up the same way.
    modulith::ui2::MainEditor first(context);
    first.setSize(modulith::ui2::MainEditor::kDefaultWidth, modulith::ui2::MainEditor::kDefaultHeight);
    modulith::ui2::EditorLayout& layout = context.layout();
    for (const modulith::patch::Chain& chain : editor.patch().chains)
      layout.folded_inserts.insert(chain.id);
    for (const modulith::patch::Module& module : editor.patch().modulators)
      layout.collapsed_modulators.insert(module.id);
    layout.macro_collapsed = true;
    layout.voice_collapsed = true;
    layout.split = 0.4f;
    layout.modulator_height = 300;
  }
  if (envelope_drawer && !editor.patch().chains.empty()) {
    // The first generator's amp envelope on with its drawer open; the second's left off.
    editor.setEnabled(editor.patch().chains[0].envelope.id, true);
    editor.setParam(editor.patch().chains[0].envelope.id, "sustain", 0.6f);
    context.layout().open_envelopes.insert(editor.patch().chains[0].id);
  }
  if (disabled) {
    // Everything that can be switched off, switched off.
    modulith::patch::Patch now = editor.patch();
    for (const modulith::patch::Chain& chain : now.chains) {
      for (const modulith::patch::Module& module : chain.sources)
        editor.setEnabled(module.id, false);
      for (const modulith::patch::Module& module : chain.inserts)
        editor.setEnabled(module.id, false);
    }
    for (const modulith::patch::Lane& lane : now.lanes)
      for (const modulith::patch::Module& module : lane.effects)
        editor.setEnabled(module.id, false);
    for (const modulith::patch::Module& module : now.modulators)
      editor.setEnabled(module.id, false);
    if (!now.chains.empty())
      context.layout().open_envelopes.insert(now.chains[0].id);
  }
  if (unison) {
    // Unison bars: seven voices at the default detune, then sixteen spread wide.
    modulith::patch::Patch now = editor.patch();
    for (size_t i = 0; i < now.chains.size(); ++i) {
      if (now.chains[i].sources.empty())
        continue;
      const std::string id = now.chains[i].sources[0].id;
      editor.setParam(id, "unison_voices", i == 0 ? 7.0f : 16.0f);
      if (i > 0)
        editor.setParam(id, "unison_detune", 9.0f);
    }
    for (const modulith::patch::Chain& chain : now.chains)
      context.layout().folded_inserts.insert(chain.id);
  }
  context.layout().modulators_collapsed = fold_modulators;
  if (std::getenv("MODULITH_SNAPSHOT_VOICE_FOLDED"))
    context.layout().voice_collapsed = true; // the voice bar folded away
  context.layout().sequencer_settings_folded = fold_settings;
  if (folded_insert && !editor.patch().chains.empty()) {
    std::string chain = editor.patch().chains[0].id;
    editor.addInsert(chain, "insert.distortion");
    if (!editor.patch().chains[0].inserts.empty())
      context.layout().collapsed_inserts.insert(editor.patch().chains[0].inserts[0].id);
  }
  if (collapse_first && !editor.patch().chains.empty())
    context.layout().collapsed_generators.insert(editor.patch().chains[0].id);
  if (collapse_first && !editor.patch().modulators.empty())
    context.layout().collapsed_modulators.insert(editor.patch().modulators[0].id); // and the first modulator to its strip
  if (unison) {
    // Every generator with unison shows some voices.
    modulith::patch::Patch now = editor.patch();
    for (const modulith::patch::Chain& chain : now.chains)
      for (const modulith::patch::Module& source : chain.sources)
        editor.setParam(source.id, "unison_voices", 5.0f);
  }
  if (airwindows && !editor.patch().lanes.empty()) {
    // Three Airwindows effects with different numbers of controls, after what is there.
    std::string lane = editor.patch().lanes[0].id;
    editor.addEffect(lane, "fx.airwindows");
    editor.setAirwindows(editor.addEffect(lane, "fx.airwindows"), 42);
    editor.setAirwindows(editor.addEffect(lane, "fx.airwindows"), 24);
  }
  if (extras_from >= 0 && !editor.patch().lanes.empty()) {
    std::string lane = editor.patch().lanes[0].id;
    for (const modulith::patch::Module& effect : std::vector<modulith::patch::Module>(editor.patch().lanes[0].effects))
      editor.removeModule(effect.id);
    const auto& extras = modulith::graph::extraEffects();
    for (int i = extras_from; i < extras_from + 4 && i < static_cast<int>(extras.size()); ++i)
      editor.addEffect(lane, std::string(extras[static_cast<size_t>(i)].type->id));
  }
  if (!filter_model.empty() && !editor.patch().chains.empty()) {
    modulith::patch::Patch before = editor.patch();
    for (const modulith::patch::Module& insert : before.chains[0].inserts)
      if (insert.type.rfind("filter.", 0) == 0)
        editor.setModuleType(insert.id, "filter." + filter_model, { { "style", static_cast<float>(filter_style) } });
  }
  if (limiter && !editor.patch().lanes.empty()) {
    std::string lane = editor.patch().lanes[0].id;
    modulith::patch::Patch before = editor.patch();
    for (const modulith::patch::Module& effect : before.lanes[0].effects)
      editor.removeModule(effect.id);
    std::string id = editor.addEffect(lane, "fx.limiter");
    editor.setParam(id, "threshold", -14.0f);
    editor.setParam(id, "ceiling", -3.0f);
    std::string air = editor.addEffect(lane, "fx.airwindows");
    const auto& all = modulith::graph::airwindowsAlgorithms();
    for (int i = 0; i < static_cast<int>(all.size()); ++i)
      if (all[static_cast<size_t>(i)].name == "Block Party")
        editor.setAirwindows(air, i);
  }
  // MODULITH_SNAPSHOT_FX="fx.reverb,fx.delay,...": the first lane holds just these effects.
  if (const char* list = std::getenv("MODULITH_SNAPSHOT_FX"); list && !editor.patch().lanes.empty()) {
    std::string lane = editor.patch().lanes[0].id;
    for (const modulith::patch::Module& effect : std::vector<modulith::patch::Module>(editor.patch().lanes[0].effects))
      editor.removeModule(effect.id);
    juce::StringArray types = juce::StringArray::fromTokens(list, ",", "");
    for (const juce::String& type : types)
      editor.addEffect(lane, type.trim().toStdString());
  }
  // MODULITH_SNAPSHOT_AIR="Mojo,Galactic,...": these Airwindows effects in the first lane.
  if (const char* list = std::getenv("MODULITH_SNAPSHOT_AIR"); list && !editor.patch().lanes.empty()) {
    std::string lane = editor.patch().lanes[0].id;
    for (const modulith::patch::Module& effect : std::vector<modulith::patch::Module>(editor.patch().lanes[0].effects))
      editor.removeModule(effect.id);
    const auto& all = modulith::graph::airwindowsAlgorithms();
    for (const juce::String& name : juce::StringArray::fromTokens(list, ",", ""))
      for (int i = 0; i < static_cast<int>(all.size()); ++i)
        if (all[static_cast<size_t>(i)].name == name.trim().toStdString())
          editor.setAirwindows(editor.addEffect(lane, "fx.airwindows"), i);
  }
  if (table_effects && !editor.patch().lanes.empty()) {
    using modulith::patch::LibraryKind;
    std::string lane = editor.patch().lanes[0].id;
    modulith::patch::Patch before = editor.patch();
    for (const modulith::patch::Module& effect : before.lanes[0].effects)
      editor.removeModule(effect.id);
    std::string shaper = editor.addEffect(lane, "fx.tableshaper");
    editor.setParam(shaper, "frame", 0.38f);
    editor.setParam(shaper, "drive", 9.0f);
    auto fold = modulith::patch::factoryTableState(LibraryKind::kCurves, "factory/Fold/Foldback");
    (*fold)["library"] = "factory/Fold/Foldback";
    editor.setState(shaper, *fold);
    std::string filter = editor.addEffect(lane, "fx.tablefilter");
    editor.setParam(filter, "frame", 0.45f);
    editor.setParam(filter, "cutoff", 86.2f);
    editor.setParam(filter, "reso", 0.3f);
    auto formant = modulith::patch::factoryTableState(LibraryKind::kFilters, "factory/Formants/Formant Morph");
    (*formant)["library"] = "factory/Formants/Formant Morph";
    editor.setState(filter, *formant);
    editor.addInsert(editor.patch().chains[0].id, "insert.tablefilter");
  }
  if (sequencer) {
    const float kSteps[] = { 16.0f, 12.0f, 5.0f };
    const float kRates[] = { 2.0f, 4.0f, 6.0f };
    for (int lane = 0; lane < 3; ++lane) {
      std::string id = editor.addModulator("mod.steps");
      editor.setParam(id, "steps", kSteps[lane]);
      editor.setParam(id, "rate", kRates[lane]);
      editor.setParam(id, "bipolar", lane == 1 ? 1.0f : 0.0f);
      for (int step = 0; step < 16; ++step)
        editor.setParam(id, "step_" + std::to_string(step + 1), 0.5f + 0.45f * std::sin(step * (1.3f + lane) + lane));
      if (lane == 0)
        editor.addRouting(id, editor.patch().chains[0].sources[0].id + ".pan", 0.4f);
    }
    {
      // A pattern with a chord, a tie, repeats and some chance.
      modulith::patch::Sequencer pattern = editor.patch().sequencer;
      pattern.enabled = true;
      pattern.current().length = 14;
      pattern.direction = 5;
      const unsigned kNotes[] = { 1, 1, 1u << 3, 0, 1u | (1u << 2) | (1u << 4), 1, 1u << 5, 1u << 4, 1, 0, 1u << 2, 1u << 1, 1u | (1u << 3), 1, 1u << 7, 1u << 6 };
      for (int step = 0; step < 16; ++step) {
        modulith::patch::SequenceStep& out = pattern.current().steps[static_cast<size_t>(step)];
        out.notes = kNotes[step];
        out.velocity = 0.5f + 0.4f * std::sin(step * 1.7f) * std::sin(step * 1.7f);
        out.gate = step == 8 ? 1.8f : step % 3 == 0 ? 0.9f : 0.5f;
        out.repeat = step == 5 ? 2 : step == 13 ? 4 : 1;
        out.chance = step % 5 == 2 ? 0.5f : 1.0f;
        out.octave = step == 6 || step == 7 ? 1 : step == 10 ? -1 : 0;
      }
      pattern.current().row_length[modulith::patch::kSequenceVelocity] = 5;
      pattern.patterns[1].steps[3].notes = 4u;
      if (chord_mode) {
        pattern.mode = 2;
        pattern.chord_play = 1;
        pattern.transport = true;
        pattern.humanise = 0.1f;
        pattern.current().chords[12] = { 2, 6, -1, -1 };
        pattern.current().chords[14] = { 2, 4, 1, -1 };
        if (roll) {
          pattern.current().chords[4].notes = { -4, 8, 15, 24 };
          pattern.current().chords[4].note_count = 4;
          context.layout().sequencer_advanced = true;
        }
        if (roll_edit) {
          pattern.current().chords[4].notes = { -4, 8, 15, 20 };
          modulith::patch::strumChords(pattern, { 0 }, modulith::patch::Strum::kUp, 0.5f);
          modulith::patch::arpeggiateChords(pattern, { 8 }, modulith::patch::Arpeggio::kUp, 1);
          modulith::patch::setChordRhythm(pattern, { 12 }, 2);
          modulith::patch::setNoteChances(pattern, { { 4, 15 } }, 0.4f);
          modulith::patch::addBass(pattern, { 14 });
        }
        if (chromatic) {
          pattern.scale = static_cast<int>(modulith::patch::sequenceScales().size()) - 1;
          pattern.current().chords[4] = { 4, 9, -1, -1 };
          pattern.current().chords[8] = { 4, 5, -1, -1 };
          pattern.current().chords[12] = { 2, 7, -1, -1 };
          pattern.current().chords[14] = { 2, 3, -1, -1, 3 };
        }
      }
      if (arp) {
        pattern.mode = 1;
        pattern.keys = 2;
        pattern.arp_style = 2;
        pattern.arp_octaves = 2;
      }
      editor.setSequencer(pattern);
    }
    host.setBpm(96.5);
    host.setTimeSignature(3, 4);
    context.layout().page = lanes_on_synth ? 0 : 2;
  }
  if (filter_block && !editor.patch().chains.empty()) {
    // A Filter Block in place of the first generator's inserts.
    const modulith::patch::Chain first = editor.patch().chains[0];
    for (const modulith::patch::Module& insert : first.inserts)
      editor.removeModule(insert.id);
    std::string id = editor.addInsert(first.id, "insert.filters");
    editor.setParam(id, "type_2", 4.0f);
    editor.setParam(id, "shaper", 1.0f);
    editor.setParam(id, "cutoff_1", 10.0f);
  }
  if (macros2)
    context.layout().macro_page = 1;
  if (advanced) {
    const modulith::patch::Patch& now = editor.patch();
    std::string osc = now.chains[0].sources[0].id;
    editor.setInfo(now.name, "", "Macro 1 opens the filter and widens the unison.", { "lead", "pluck", "wide" });
    editor.setMidiMapping(1, osc + ".wave_frame");
    editor.setMidiMapping(74, osc + ".pan");
    editor.setAutomationSlot(0, now.macros[0].id + ".value");
    editor.setAutomationSlot(1, osc + ".level");
    context.layout().page = 3;
  }
  if (matrix) {
    // A few routings of each kind, one bypassed, one with a curved remap.
    const modulith::patch::Patch& now = editor.patch();
    std::string osc = now.chains[0].sources[0].id;
    std::string lfo = now.modulators.size() > 1 ? now.modulators[1].id : now.modulators[0].id;
    editor.addRouting(now.modulators[0].id, osc + ".level", 1.0f);
    std::string curved = editor.addRouting(lfo, osc + ".pan", 0.42f);
    editor.addRouting(now.macros[0].id, osc + ".unison_detune", 0.5f);
    std::string off = editor.addRouting(now.macros[0].id, osc + ".unison_blend", -0.2f);
    editor.addRouting("voice.velocity", osc + ".distortion_amount", -0.35f);
    if (const modulith::patch::Routing* routing = editor.patch().findRouting(off)) {
      modulith::patch::Routing changed = *routing;
      changed.bypass = true;
      editor.setRouting(changed);
    }
    if (const modulith::patch::Routing* routing = editor.patch().findRouting(curved)) {
      modulith::patch::Routing changed = *routing;
      changed.bipolar = true;
      LineGenerator line;
      line.initLinear();
      line.addPoint(1, { 0.5f, 0.75f });
      line.setSmooth(true);
      changed.map = line.stateToJson();
      editor.setRouting(changed);
      editor.addRouting(lfo, curved + ".amount", 0.6f);
    }
    context.layout().page = 1;
  }
  modulith::ui2::MainEditor main(context);
  main.setSize(modulith::ui2::MainEditor::kDefaultWidth, fx ? modulith::ui2::MainEditor::kDefaultFxHeight :
               gallery || generators2 || generators3 ? 2300 : tall ? 1500 : modulith::ui2::MainEditor::kDefaultHeight);
  if (drop) {
    // Issue #2: an audio file dropped on the wavetable generator becomes its wavetable, on
    // the sampler its sample; a text file is refused, and so is audio on an effect.
    juce::File folder = juce::File::createTempFile("modulith-drop");
    folder.createDirectory();
    juce::File wav = folder.getChildFile("Dropped Tone.wav");
    {
      juce::WavAudioFormat format;
      auto stream = wav.createOutputStream();
      std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.release(), 44100.0, 1, 16, {}, 0));
      juce::AudioBuffer<float> tone(1, 8192);
      for (int i = 0; i < tone.getNumSamples(); ++i)
        tone.setSample(0, i, 0.5f * std::sin(i * 2.0f * juce::MathConstants<float>::pi * 220.0f / 44100.0f));
      writer->writeFromAudioSampleBuffer(tone, 0, tone.getNumSamples());
    }
    juce::File text = folder.getChildFile("notes.txt");
    text.replaceWithText("not audio");
    std::vector<modulith::ui2::ModulePanel*> panels;
    std::function<void(juce::Component&)> collect = [&](juce::Component& c) {
      if (auto* panel = dynamic_cast<modulith::ui2::ModulePanel*>(&c))
        panels.push_back(panel);
      for (auto* child : c.getChildren())
        collect(*child);
    };
    collect(main);
    int failures = 0;
    auto fail = [&](const std::string& why) {
      std::cerr << "drop: " << why << "\n";
      ++failures;
    };
    auto stateName = [&](const std::string& id) {
      const modulith::patch::Module* module = editor.patch().findModule(id);
      if (!module || !module->state.is_object())
        return std::string();
      // A wavetable keeps its name at the top; a sample under "sample" (or the first slot).
      if (module->state.count("name") && module->state["name"].is_string())
        return module->state["name"].get<std::string>();
      return module->state.dump();
    };
    int dropped = 0;
    for (modulith::ui2::ModulePanel* panel : panels) {
      const modulith::patch::Module* module = editor.patch().findModule(panel->moduleId());
      if (!module)
        continue;
      juce::StringArray audio{ wav.getFullPathName() };
      juce::StringArray other{ text.getFullPathName() };
      bool takes = module->type == "gen.wavetable" || module->type == "gen.sampler";
      if (panel->isInterestedInFileDrag(other))
        fail(module->type + " wants a text file");
      if (module->type.rfind("gen.", 0) != 0 && panel->isInterestedInFileDrag(audio))
        fail(module->type + " wants audio");
      if (!takes)
        continue;
      if (!panel->isInterestedInFileDrag(audio)) {
        fail(module->type + " refuses audio");
        continue;
      }
      std::string id = panel->moduleId();
      panel->filesDropped(audio, 10, 10);
      editor.idle();
      if (stateName(id).find("Dropped Tone") == std::string::npos)
        fail(module->type + " did not load the dropped file: " + stateName(id).substr(0, 120));
      ++dropped;
    }
    if (dropped < 2)
      fail("expected a wavetable and a sampler in the demo patch, dropped on " + std::to_string(dropped));
    folder.deleteRecursively();
    std::cout << "dropped on " << dropped << " generators, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
  }
  if (!fm6_id.empty() && std::getenv("MODULITH_SNAPSHOT_FM6_DRIVE")) {
    // Drives the six-operator drawer (open on operator 2) with the mouse and checks each edit
    // reached the voice.
    std::function<modulith::ui2::Fm6Drawer*(juce::Component&)> find = [&](juce::Component& c) -> modulith::ui2::Fm6Drawer* {
      if (auto* drawer = dynamic_cast<modulith::ui2::Fm6Drawer*>(&c))
        return drawer;
      for (auto* child : c.getChildren())
        if (auto* found = find(*child))
          return found;
      return nullptr;
    };
    modulith::ui2::Fm6Drawer* drawer = find(main);
    if (!drawer) {
      std::cerr << "fm6 drive: no drawer\n";
      return 1;
    }
    auto voice = [&] { return modulith::ui2::fm6Voice(context, fm6_id); };
    auto source = juce::Desktop::getInstance().getMainMouseSource();
    auto event = [&](juce::Point<int> at, juce::Point<int> down, bool dragged, juce::ModifierKeys mods = juce::ModifierKeys()) {
      juce::Time now = juce::Time::getCurrentTime();
      return juce::MouseEvent(source, at.toFloat(), mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, drawer, drawer, now, down.toFloat(), now, 1,
                              dragged);
    };
    auto drag = [&](juce::Point<int> from, juce::Point<int> to) {
      drawer->mouseDown(event(from, from, false, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
      for (int step = 1; step <= 10; ++step)
        drawer->mouseDrag(event(from + (to - from) * step / 10, from, true, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
      drawer->mouseUp(event(to, from, true));
    };
    auto click = [&](juce::Point<int> at) {
      drawer->mouseDown(event(at, at, false, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
      drawer->mouseUp(event(at, at, false));
    };
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
      std::cout << (ok ? "ok   " : "FAIL ") << what << "\n";
      failures += ok ? 0 : 1;
    };
    const int op2 = 4 * 21; // operator 2's bytes
    auto before = voice();
    auto level = drawer->fieldArea("Level").getCentre();
    drag(level, level - juce::Point<int>(0, 30));
    expect(voice()[op2 + 16] == before[op2 + 16] + 10, "dragging Level up 30 pixels adds 10");
    before = voice();
    auto point = drawer->envelopePoint(2);
    drag(point, point + juce::Point<int>(0, 40));
    expect(voice()[op2 + 5] < before[op2 + 5], "dragging the end of stage 2 down lowers level 2");
    before = voice();
    point = drawer->envelopePoint(1);
    drag(point, point + juce::Point<int>(40, 0));
    expect(voice()[op2 + 0] < before[op2 + 0], "dragging the end of stage 1 right slows rate 1");
    before = voice();
    click(drawer->fieldArea("Mode").getCentre());
    expect(voice()[op2 + 17] == 1, "clicking Mode makes it fixed");
    click(drawer->fieldArea("On").getCentre());
    expect((voice()[155] & (1 << 4)) == 0, "clicking On turns operator 2 off");
    before = voice();
    juce::MouseWheelDetails wheel{ 0.0f, 0.5f, false, false, false };
    drawer->mouseWheelMove(event(drawer->fieldArea("Coarse").getCentre(), drawer->fieldArea("Coarse").getCentre(), false), wheel);
    expect(voice()[op2 + 18] == before[op2 + 18] + 1, "scrolling up on Coarse adds 1");
    click(drawer->tabArea(3).getCentre());
    expect(modulith::ui2::fm6DrawerTab(context, fm6_id) == 3, "clicking the OP 4 tab shows operator 4");
    click(drawer->tabArea(modulith::ui2::kFm6Lfo).getCentre());
    auto speed = drawer->fieldArea("Speed").getCentre();
    before = voice();
    drag(speed, speed - juce::Point<int>(0, 15));
    expect(voice()[137] == before[137] + 5, "dragging the LFO's Speed up 15 pixels adds 5");
    return failures == 0 ? 0 : 1;
  }
  if (browser_root != juce::File()) {
    // A small library to look at, unless the folder already has one.
    if (browser_root.findChildFiles(juce::File::findFiles, true, "*.modulith").isEmpty()) {
      const char* presets[][4] = { { "Warm Pad", "Pad", "Modulith", "Factory" }, { "Round Bass", "Bass", "Tester", "User" },
                                   { "Glass Keys", "Keys", "Tester", "Sketches" }, { "Stepping Stones", "Sequence", "Modulith", "Factory" },
                                   { "Brass Stab", "Lead", "Modulith", "Factory" }, { "Wood Block", "Percussion", "Modulith", "Factory" },
                                   { "Vowel Morph", "Experiment", "Modulith", "Factory" } };
      for (const auto& preset : presets) {
        editor.setInfo(preset[0], preset[2], "", { preset[1] });
        context.savePreset(browser_root.getChildFile(preset[3]).getChildFile(juce::String(preset[0]) + ".modulith"));
      }
    }
    main.showBrowser(true);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(800); // the background scan
  }
  bool play_gallery = play && gallery; (void)play_gallery;
  if (play) {
    // Hold a chord for a while with audio running and the editor's timer ticking, so the
    // displays are caught mid-movement: modulators drive the filter, the frame and a knob.
    const modulith::patch::Patch& now = editor.patch();
    std::string osc = now.chains[0].sources[0].id;
    std::string lfo = now.modulators.size() > 1 ? now.modulators[1].id : now.modulators[0].id;
    editor.addRouting(lfo, osc + ".pan", 0.8f);
    editor.addRouting(lfo, osc + ".wave_frame", 0.6f);
    editor.addRouting(now.modulators[0].id, osc + ".unison_detune", 0.5f);
    // Several routings into one knob, a big knob and a knob with little room.
    editor.addRouting(lfo, osc + ".spectral_morph_amount", 0.7f);
    editor.addRouting(now.modulators[0].id, osc + ".spectral_morph_amount", -0.4f);
    editor.addRouting(now.macros[0].id, osc + ".spectral_morph_amount", 0.3f);
    editor.addRouting(lfo, osc + ".level", -0.5f);
    editor.addRouting(now.modulators[0].id, osc + ".distortion_amount", 0.6f);
    if (!now.chains[0].inserts.empty())
      editor.addRouting(lfo, now.chains[0].inserts[0].id + ".cutoff", 0.5f);
    host.idle();
    juce::AudioBuffer<float> audio(2, 512);
    for (int tick = 0; tick < 45; ++tick) {
      for (int block = 0; block < 3; ++block) {
        juce::MidiBuffer midi;
        if (tick == 2 && block == 0) {
          midi.addEvent(juce::MidiMessage::noteOn(1, 57, 0.8f), 0);
          midi.addEvent(juce::MidiMessage::noteOn(1, 64, 0.8f), 0);
        }
        audio.clear();
        host.processBlock(audio, midi);
      }
      host.idle();
      juce::MessageManager::getInstance()->runDispatchLoopUntil(34);
    }
  }
  juce::Image image;
  if (menu_look) {
    // The pop-up menu's look, drawn item by item as the menu window would.
    modulith::ui2::LookAndFeel look;
    struct Row {
        const char* text;
        bool separator, ticked, sub, active;
    };
    const Row rows[] = { { "Browse Presets", false, false, false, true },   { "Save Preset", false, false, false, true },
                         { "Open External Preset...", false, false, false, true }, { "", true, false, false, true },
                         { "Initialize Preset", false, false, false, true }, { "", true, false, false, true },
                         { "Power Scale", false, true, false, true },      { "Modulators", false, false, true, true },
                         { "Unavailable", false, false, false, false } };
    int width = 0, height = 16;
    for (const Row& row : rows) {
      int w = 0, h = 0;
      look.getIdealPopupMenuItemSize(row.text, row.separator, 24, w, h);
      width = std::max(width, w);
      height += h;
    }
    width += 16;
    image = juce::Image(juce::Image::ARGB, width + 40, height + 40, true);
    juce::Graphics g(image);
    g.fillAll(juce::Colour(0xff2c2f33));
    g.setOrigin(20, 20);
    look.drawPopupMenuBackground(g, width, height);
    int y = 8;
    int index = 0;
    for (const Row& row : rows) {
      int w = 0, h = 0;
      look.getIdealPopupMenuItemSize(row.text, row.separator, 24, w, h);
      look.drawPopupMenuItem(g, { 8, y, width - 16, h }, row.separator, row.active, index == 1, row.ticked, row.sub, row.text, {},
                             nullptr, nullptr);
      y += h;
      ++index;
    }
  } else if (wavetable_editor) {
    // Exercise every component type's editor and controls, then show the result.
    std::string osc = editor.patch().chains[0].sources[0].id;
    modulith::ui2::WavetableEditor wavetable(context, osc);
    wavetable.setSize(main.getWidth(), main.getHeight());
    for (int i = 0; i < WavetableComponentFactory::numSourceTypes(); ++i)
      wavetable.addSource(i);
    wavetable.select(0, 0);
    for (int i = 0; i < WavetableComponentFactory::numModifierTypes(); ++i)
      wavetable.addModifier(i);
    for (int c = 0; c < wavetable.creator().getGroup(0)->numComponents(); ++c) {
      wavetable.select(0, c);
      (void)wavetable.createComponentSnapshot(wavetable.getLocalBounds(), true, 0.25f);
    }
    const json& state = editor.patch().findModule(osc)->state;
    int groups = state.is_object() && state.count("groups") ? static_cast<int>(state["groups"].size()) : 0;
    int expected = 1 + WavetableComponentFactory::numSourceTypes();
    if (groups != expected) {
      std::cerr << "wavetable editor: expected " << expected << " groups in the patch, found " << groups << "\n";
      return 1;
    }
    wavetable.select(0, 1 + WavetableComponentFactory::getModifierType(3) - WavetableComponentFactory::kBeginModifierTypes);
    image = wavetable.createComponentSnapshot(wavetable.getLocalBounds(), true, 1.0f);
  } else {
    if (source_menu && !editor.patch().modulators.empty()) {
      modulith::patch::Patch now = editor.patch();
      std::string source = now.modulators[0].id;
      editor.addRouting(source, now.chains[0].sources[0].id + ".level", 0.5f);
      editor.addRouting(source, now.chains[0].sources[0].id + ".pan", -0.3f);
      std::function<juce::Component*(juce::Component&)> first = [&](juce::Component& parent) -> juce::Component* {
        for (juce::Component* child : parent.getChildren()) {
          if (dynamic_cast<modulith::ui2::ParamControl*>(child))
            return child;
          if (juce::Component* found = first(*child))
            return found;
        }
        return nullptr;
      };
      if (juce::Component* anchor = first(main))
        modulith::ui2::showRoutingMenu(context, *anchor, source, true, modulith::ui2::sourceMenuItems(context, source));
    }
    if (sequencer) {
      // The pattern as the MIDI handle would drag it out: written, read back and described.
      for (juce::Component* child : main.getChildren()) {
        auto* page = dynamic_cast<modulith::ui2::SequencerPage*>(child);
        if (!page)
          continue;
        juce::File written = page->writePatternMidi(juce::File(args[0]).getParentDirectory());
        juce::FileInputStream stream(written);
        juce::MidiFile midi;
        if (!written.existsAsFile() || !stream.openedOk() || !midi.readFrom(stream)) {
          std::cerr << "pattern MIDI: could not write or read " << written.getFullPathName() << "\n";
          return 1;
        }
        int notes = 0;
        double last = 0.0;
        const juce::MidiMessageSequence* track = midi.getTrack(0);
        for (int i = 0; track && i < track->getNumEvents(); ++i) {
          notes += track->getEventPointer(i)->message.isNoteOn() ? 1 : 0;
          last = std::max(last, track->getEventPointer(i)->message.getTimeStamp());
        }
        std::cout << "pattern MIDI: " << written.getFileName() << ", " << midi.getNumTracks() << " track, " << notes
                  << " notes, " << last / midi.getTimeFormat() << " beats\n";
      }
    }
    if (scrolled) {
      for (juce::Component* child : main.getChildren())
        if (auto* page = dynamic_cast<modulith::ui2::SequencerPage*>(child))
          page->scrollSections(220.0f, 160.0f);
    }
    if (roll_edit) {
      for (juce::Component* child : main.getChildren())
        if (auto* page = dynamic_cast<modulith::ui2::SequencerPage*>(child))
          page->pickRollChords({ 4 }, true);
    }
    if (chord_mode && !roll) {
      for (juce::Component* child : main.getChildren())
        if (auto* page = dynamic_cast<modulith::ui2::SequencerPage*>(child))
          page->openChordPanel(4);
    }
    if (sequencer_large) {
      if (largest)
        context.layout().sequencer_scale = 2.0f;
      for (juce::Component* child : main.getChildren())
        if (auto* page = dynamic_cast<modulith::ui2::SequencerPage*>(child))
          page->setExpanded(true);
    }
    if (control_menu) {
      modulith::patch::Patch now = editor.patch();
      std::string target = now.chains[0].sources[0].id + ".level";
      int count = 0;
      for (const modulith::patch::Module& modulator : now.modulators) {
        std::string id = editor.addRouting(modulator.id, target, count == 1 ? -0.25f : 0.5f + 0.25f * count);
        if (const modulith::patch::Routing* made = editor.patch().findRouting(id)) {
          modulith::patch::Routing changed = *made;
          changed.bipolar = count == 2;
          changed.bypass = count == 0;
          editor.setRouting(changed);
        }
        count++;
      }
      std::function<bool(juce::Component&)> open = [&](juce::Component& parent) {
        for (juce::Component* child : parent.getChildren()) {
          auto* control = dynamic_cast<modulith::ui2::ParamControl*>(child);
          if (control && control->moduleId() + "." + control->paramName() == target) {
            control->openMenu();
            return true;
          }
          if (open(*child))
            return true;
        }
        return false;
      };
      if (!open(main))
        std::cerr << "control menu: no control for " << target << "\n";
    }
    image = main.createComponentSnapshot(main.getLocalBounds(), true, 1.0f);
    if (shapes) {
      std::string lfo;
      for (const auto& module : editor.patch().modulators)
        if (module.type.rfind("mod.lfo", 0) == 0 && lfo.empty())
          lfo = module.id;
      if (lfo.empty()) {
        std::cerr << "shapes: no LFO in the patch\n";
        return 1;
      }
      juce::File root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("modulith_snapshot_shapes");
      root.deleteRecursively();
      {
        modulith::patch::ShapeLibrary library(root);
        const auto& factory = modulith::patch::factoryShapes();
        library.setFavorite(factory[1].id, true);
        library.setFavorite(factory[20].id, true);
        library.save("My Pump", "#sidechain", factory[30].line);
        library.setCompact(true);
      }
      editor.setState(lfo, *modulith::ui2::ShapeBrowser::stateFor(modulith::patch::ShapeLibrary(root), modulith::patch::factoryShapes()[1]));
      juce::Image both(juce::Image::ARGB, 1420, 580, true);
      juce::Graphics g(both);
      g.fillAll(juce::Colour(0xff111214));
      int x = 10;
      for (int pass = 0; pass < 2; ++pass) {
        modulith::ui2::ShapeBrowser browser(context, lfo, root, modulith::patch::LibraryKind::kShapes, modulith::ui2::skin::sectionColour("mod.lfo"), nullptr);
        browser.setLookAndFeel(&main.getLookAndFeel());
        g.drawImageAt(browser.createComponentSnapshot(browser.getLocalBounds(), true, 1.0f), x, 10);
        x += browser.getWidth() + 20;
        browser.setLookAndFeel(nullptr);
        modulith::patch::ShapeLibrary(root).setCompact(false);
      }
      root.deleteRecursively();
      image = both;
    }
    if (tables) {
      std::string osc;
      for (const auto& chain : editor.patch().chains)
        for (const auto& module : chain.sources)
          if (module.type == "gen.wavetable" && osc.empty())
            osc = module.id;
      if (osc.empty()) {
        std::cerr << "tables: no wavetable oscillator in the patch\n";
        return 1;
      }
      juce::File root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("modulith_snapshot_tables");
      root.deleteRecursively();
      // MODULITH_SNAPSHOT_KIND: "curves" or "filters" for a table effect's browser instead.
      const char* kind_name = std::getenv("MODULITH_SNAPSHOT_KIND");
      modulith::patch::LibraryKind kind = kind_name && std::string(kind_name) == "curves" ? modulith::patch::LibraryKind::kCurves
                                          : kind_name && std::string(kind_name) == "filters" ? modulith::patch::LibraryKind::kFilters
                                                                                             : modulith::patch::LibraryKind::kWavetables;
      if (kind != modulith::patch::LibraryKind::kWavetables) {
        std::string type = kind == modulith::patch::LibraryKind::kCurves ? "fx.tableshaper" : "fx.tablefilter";
        osc = editor.addEffect(editor.patch().lanes[0].id, type);
        juce::File tables_root = root.getChildFile("Tables");
        modulith::patch::ShapeLibrary library(tables_root, kind);
        library.setCompact(true);
        const auto& factory = modulith::patch::factoryEntries(kind);
        modulith::patch::ShapeLibrary(tables_root, kind).setFavorite(factory[1].id, true);
        modulith::patch::ShapeLibrary opened(tables_root, kind);
        auto start = opened.find(factory[kind == modulith::patch::LibraryKind::kCurves ? 8 : 11].id);
        editor.setState(osc, *modulith::ui2::ShapeBrowser::stateFor(opened, *start));
        juce::Image both(juce::Image::ARGB, 1420, 580, true);
        juce::Graphics g(both);
        g.fillAll(juce::Colour(0xff111214));
        int x = 10;
        for (int pass = 0; pass < 2; ++pass) {
          modulith::ui2::ShapeBrowser browser(context, osc, tables_root, kind, modulith::ui2::skin::sectionColour(type), nullptr);
          browser.setLookAndFeel(&main.getLookAndFeel());
          for (int i = 0; i < 20; ++i)
            (void)browser.createComponentSnapshot(browser.getLocalBounds(), true, 1.0f);
          g.drawImageAt(browser.createComponentSnapshot(browser.getLocalBounds(), true, 1.0f), x, 10);
          x += browser.getWidth() + 20;
          browser.setLookAndFeel(nullptr);
          modulith::patch::ShapeLibrary(tables_root, kind).setCompact(false);
        }
        root.deleteRecursively();
        image = both;
        tables = false;
      }
    }
    if (tables) {
      std::string osc;
      for (const auto& chain : editor.patch().chains)
        for (const auto& module : chain.sources)
          if (module.type == "gen.wavetable" && osc.empty())
            osc = module.id;
      juce::File root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("modulith_snapshot_tables");
      root.deleteRecursively();
      {
        modulith::patch::ShapeLibrary library(root, modulith::patch::LibraryKind::kWavetables);
        library.setFavorite("factory/Analog/PWM", true);
        library.save("My Saw", "", *modulith::patch::factoryWavetableState("factory/Analog/Sync Saw"));
        library.save("My Fold", "", *modulith::patch::factoryWavetableState("factory/Digital/Fold"), "Complex");
        library.save("My FM", "", *modulith::patch::factoryWavetableState("factory/Digital/FM 2:1"), "Complex");
        juce::File vowels = library.save("Choir", "", *modulith::patch::factoryWavetableState("factory/Vocal/Vowels"), "Physical");
        library.setCompact(true);
        // The last one picked: the oscillator, on its own saw, opens there.
        library.setLast(root.getChildFile("Complex/My FM.modtable").getFullPathName().toStdString());
        (void)vowels;
      }
      modulith::patch::ShapeLibrary library(root, modulith::patch::LibraryKind::kWavetables);
      // MODULITH_SNAPSHOT_TABLE: another table to open on (so each folder can be looked at).
      if (const char* start = std::getenv("MODULITH_SNAPSHOT_TABLE")) {
        auto opened = library.find(start);
        if (!opened) {
          std::cerr << "tables: no such table\n";
          return 1;
        }
        editor.setState(osc, *modulith::ui2::ShapeBrowser::stateFor(library, *opened));
      }
      else
        editor.setState(osc, modulith::patch::json());
      juce::Image both(juce::Image::ARGB, 1420, 580, true);
      juce::Graphics g(both);
      g.fillAll(juce::Colour(0xff111214));
      int x = 10;
      for (int pass = 0; pass < 2; ++pass) {
        modulith::ui2::ShapeBrowser browser(context, osc, root, modulith::patch::LibraryKind::kWavetables,
                                            modulith::ui2::skin::sectionColour("gen.wavetable"), nullptr);
        browser.setLookAndFeel(&main.getLookAndFeel());
        // Every picture drawn (the browser draws some per paint).
        for (int i = 0; i < 20; ++i)
          (void)browser.createComponentSnapshot(browser.getLocalBounds(), true, 1.0f);
        g.drawImageAt(browser.createComponentSnapshot(browser.getLocalBounds(), true, 1.0f), x, 10);
        x += browser.getWidth() + 20;
        browser.setLookAndFeel(nullptr);
        modulith::patch::ShapeLibrary(root, modulith::patch::LibraryKind::kWavetables).setCompact(false);
      }
      root.deleteRecursively();
      image = both;
    }
    if (dialog) {
      // A rename dialog over the editor, with a tooltip and two toggles beside it.
      juce::AlertWindow window("Rename", "", juce::MessageBoxIconType::NoIcon, nullptr);
      window.setLookAndFeel(&main.getLookAndFeel());
      window.addTextEditor("name", "Amp");
      window.addButton("Rename", 1);
      window.addButton("Cancel", 0);
      juce::Image box = window.createComponentSnapshot(window.getLocalBounds(), true, 1.0f);
      juce::Graphics g(image);
      g.drawImageAt(box, 300, 200);
      auto& look = main.getLookAndFeel();
      juce::String tip = "Drag the handle onto a control to drive it with this macro. Right-click to see what it drives.";
      auto bounds = look.getTooltipBounds(tip, { 300, 200 + box.getHeight() + 20 }, main.getLocalBounds());
      juce::Image tooltip(juce::Image::ARGB, bounds.getWidth(), bounds.getHeight(), true);
      {
        juce::Graphics t(tooltip);
        look.drawTooltip(t, tip, bounds.getWidth(), bounds.getHeight());
      }
      g.drawImageAt(tooltip, 300, 220 + box.getHeight());
      juce::ToggleButton legato("Legato"), mpe("MPE");
      legato.setLookAndFeel(&look);
      mpe.setLookAndFeel(&look);
      legato.setToggleState(true, juce::dontSendNotification);
      legato.setSize(120, 24);
      mpe.setSize(120, 24);
      g.drawImageAt(legato.createComponentSnapshot(legato.getLocalBounds()), 300, 300 + box.getHeight());
      g.drawImageAt(mpe.createComponentSnapshot(mpe.getLocalBounds()), 440, 300 + box.getHeight());
      legato.setLookAndFeel(nullptr);
      mpe.setLookAndFeel(nullptr);
      window.setLookAndFeel(nullptr);
    }
  }

  juce::File out(juce::File::getCurrentWorkingDirectory().getChildFile(args[0]));
  out.deleteFile();
  juce::FileOutputStream stream(out);
  juce::PNGImageFormat png;
  if (!stream.openedOk() || !png.writeImageToStream(image, stream)) {
    std::cerr << "could not write " << out.getFullPathName() << "\n";
    return 1;
  }
  std::cout << "wrote " << out.getFullPathName() << "\n";
  return 0;
}

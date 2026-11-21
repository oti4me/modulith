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

#include "preset_serializer.h"

#include "midi_manager.h"
#include "modulation_connection_processor.h"
#include "patch_model.h"
#include "producers_module.h"
#include "preset_migrations.h"
#include "sample_source.h"
#include "sound_engine.h"
#include "synth_base.h"
#include "synth_constants.h"
#include "synth_oscillator.h"
#include "user_config.h"

json PresetSerializer::stateToJson(SynthBase* synth) {
  json settings_data;
  modulith::control_map& controls = synth->getControls();
  const modulith::ParameterRegistry& registry = synth->getParameterRegistry();
  for (auto& control : controls) {
    // Modulith-only parameters at their default are left out (they load as the default).
    const modulith::ValueDetails& details = registry.getDetails(control.first);
    if (details.version_added >= modulith::kFirstModulithParameterVersion &&
        control.second->value() == details.default_value)
      continue;
    settings_data[control.first] = control.second->value();
  }

  modulith::Sample* sample = synth->getSample();
  if (sample)
    settings_data["sample"] = sample->stateToJson();

  json modulations;
  modulith::ModulationConnectionBank& modulation_bank = synth->getModulationBank();
  // The classic 64 entries always (older readers expect them), more only when used.
  int num_saved = modulith::kClassicModulationConnections;
  for (int i = modulith::kClassicModulationConnections; i < modulith::kMaxModulationConnections; ++i) {
    if (!modulation_bank.atIndex(i)->destination_name.empty())
      num_saved = i + 1;
  }
  for (int i = 0; i < num_saved; ++i) {
    modulith::ModulationConnection* connection = modulation_bank.atIndex(i);
    json modulation_data;
    modulation_data["source"] = connection->source_name;
    modulation_data["destination"] = connection->destination_name;

    LineGenerator* line_mapping = connection->modulation_processor->lineMapGenerator();
    if (!line_mapping->linear())
      modulation_data["line_mapping"] = line_mapping->stateToJson();

    modulations.push_back(modulation_data);
  }

  settings_data["modulations"] = modulations;

  if (synth->getWavetableCreator(0)) {
    json wavetables;
    int num_slots = synth->getEngine()->getProducers()->numOscillatorSlots();
    for (int i = 0; i < num_slots; ++i) {
      WavetableCreator* wavetable_creator = synth->getWavetableCreator(i);
      wavetables.push_back(wavetable_creator ? wavetable_creator->stateToJson() : json()); // null: removed slot
    }

    settings_data["wavetables"] = wavetables;
  }

  json lfos;
  // Classic eight, then added LFOs by number (null for numbers not in use).
  int num_lfos = modulith::kNumLfos;
  for (const std::string& id : synth->modulatorIds()) {
    if (id.compare(0, 4, "lfo_") == 0)
      num_lfos = std::max(num_lfos, std::atoi(id.c_str() + 4));
  }
  for (int i = 0; i < num_lfos; ++i) {
    LineGenerator* lfo_source = synth->getLfoSource(i);
    lfos.push_back(lfo_source ? lfo_source->stateToJson() : json());
  }

  settings_data["lfos"] = lfos;

  json data;
  data["synth_version"] = PresetMigrations::kFormatVersion;
  data["format"] = PresetMigrations::kPresetFormat;
  synth->effectLayoutToJson(data);
  synth->automationSlotsToJson(data);
  data["preset_name"] = synth->getPresetName().toStdString();
  data["author"] = synth->getAuthor().toStdString();
  data["comments"] = synth->getComments().toStdString();
  data["preset_style"] = synth->getStyle().toStdString();
  for (int i = 0; i < modulith::kNumMacros; ++i) {
    std::string name = synth->getMacroName(i).toStdString();
    data["macro" + std::to_string(i + 1)] = name;
  }
  data["settings"] = settings_data;
  nestControls(synth, data);
  return data;
}

void PresetSerializer::nestControls(SynthBase* synth, json& data) {
  PatchModel patch = PatchModel::fromSynth(synth);
  modulith::control_map& controls = synth->getControls();
  json& settings = data["settings"];

  std::map<std::string, json> params;
  json globals = json::object();
  std::vector<std::string> moved;
  for (auto& entry : settings.items()) {
    const std::string& name = entry.key();
    if (controls.count(name) == 0)
      continue; // structured state (modulations, wavetables, ...) stays in settings
    std::string owner = patch.ownerOf(name);
    if (owner == PatchModel::kGlobalId)
      globals[name] = entry.value();
    else
      params[owner][name.substr(owner.size() + 1)] = entry.value();
    moved.push_back(name);
  }
  for (const std::string& name : moved)
    settings.erase(name);

  json modules = json::array();
  for (const PatchModel::Instance& instance : patch.instances()) {
    bool has_params = params.count(instance.id) > 0;
    // Connections only when they carry values; every other instance is part of the patch.
    if (instance.type && instance.type->id == "mod.connection" && !has_params)
      continue;
    json module;
    module["id"] = instance.id;
    module["type"] = instance.type ? instance.type->id : std::string();
    module["name"] = instance.name;
    if (has_params)
      module["params"] = params[instance.id];
    modules.push_back(module);
  }
  data["modules"] = modules;
  data["globals"] = globals;

  if (data.count("automation_slots")) {
    for (auto& slot : data["automation_slots"].items())
      slot.value() = patch.addressOf(slot.value().get<std::string>());
  }
}

void PresetSerializer::flattenControls(json& data) {
  if (data.count("automation_slots") && data["automation_slots"].is_object()) {
    for (auto& slot : data["automation_slots"].items()) {
      if (slot.value().is_string())
        slot.value() = PatchModel::controlFor(slot.value().get<std::string>());
    }
  }
  if (!data.count("modules") || !data["modules"].is_array())
    return;

  if (!data.count("settings") || !data["settings"].is_object())
    data["settings"] = json::object();
  json& settings = data["settings"];
  for (json& module : data["modules"]) {
    if (!module.count("params") || !module["params"].is_object())
      continue;
    std::string id = module.value("id", std::string());
    for (auto& param : module["params"].items())
      settings[id + "_" + param.key()] = param.value();
    module.erase("params");
  }
  if (data.count("globals") && data["globals"].is_object()) {
    for (auto& global : data["globals"].items())
      settings[global.key()] = global.value();
    data.erase("globals");
  }
}

void PresetSerializer::loadControls(SynthBase* synth, const json& data) {
  modulith::control_map controls = synth->getControls();
  for (auto& control : controls) {
    std::string name = control.first;
    if (data.count(name)) {
      modulith::mono_float value = data[name];
      control.second->set(value);
    }
    else {
      modulith::ValueDetails details = synth->getParameterRegistry().getDetails(name);
      control.second->set(details.default_value);
    }
  }

  synth->modWheelGuiChanged(controls["mod_wheel"]->value());
}

void PresetSerializer::loadModulations(SynthBase* synth, const json& modulations) {
  synth->clearModulations();
  synth->ensureModulationConnections(static_cast<int>(modulations.size()));
  modulith::ModulationConnectionBank& modulation_bank = synth->getModulationBank();
  int index = 0;
  for (const json& modulation : modulations) {
    if (index >= modulith::kMaxModulationConnections)
      break;
    std::string source = modulation["source"];
    std::string destination = modulation["destination"];
    modulith::ModulationConnection* connection = modulation_bank.atIndex(index);
    index++;

    if (synth->getEngine()->getModulationSource(source) == nullptr ||
        synth->getEngine()->getMonoModulationDestination(destination) == nullptr) {
      continue;
    }

    if (source.length() && destination.length()) {
      connection->source_name = source;
      connection->destination_name = destination;
      synth->connectModulation(connection);
    }

    if (modulation.count("line_mapping"))
      connection->modulation_processor->lineMapGenerator()->jsonToState(modulation["line_mapping"]);
    else
      connection->modulation_processor->lineMapGenerator()->initLinear();
  }
}

void PresetSerializer::loadSample(SynthBase* synth, const json& json_sample) {
  modulith::Sample* sample = synth->getSample();
  if (sample)
    sample->jsonToState(json_sample);
}

void PresetSerializer::loadWavetables(SynthBase* synth, const json& wavetables) {
  if (synth->getWavetableCreator(0) == nullptr)
    return;

  int i = 0;
  for (const json& wavetable : wavetables) {
    WavetableCreator* wavetable_creator = synth->getWavetableCreator(i++);
    if (wavetable_creator == nullptr || wavetable.is_null())
      continue;
    wavetable_creator->jsonToState(wavetable);
    wavetable_creator->render();
  }
}

void PresetSerializer::loadLfos(SynthBase* synth, const json& lfos) {
  int i = 0;
  for (const json& lfo : lfos) {
    LineGenerator* lfo_source = synth->getLfoSource(i++);
    if (lfo_source == nullptr || lfo.is_null())
      continue;
    lfo_source->jsonToState(lfo);
    lfo_source->render();
  }
}

void PresetSerializer::loadSaveState(std::map<std::string, String>& state, json data) {
  if (data.count("preset_name")) {
    std::string preset_name = data["preset_name"];
    state["preset_name"] = preset_name;
  }

  if (data.count("author")) {
    std::string author = data["author"];
    state["author"] = author;
  }

  if (data.count("comments")) {
    std::string comments = data["comments"];
    state["comments"] = comments;
  }

  if (data.count("preset_style")) {
    std::string style = data["preset_style"];
    state["style"] = style;
  }

  for (int i = 0; i < modulith::kNumMacros; ++i) {
    std::string key = "macro" + std::to_string(i + 1);
    if (data.count(key)) {
      std::string name = data[key];
      state[key] = name;
    }
    else
      state[key] = "MACRO " + std::to_string(i + 1);
  }
}

void PresetSerializer::initSaveInfo(std::map<std::string, String>& save_info) {
  save_info["preset_name"] = "";
  save_info["author"] = "";
  save_info["comments"] = "";
  save_info["style"] = "";

  for (int i = 0; i < modulith::kNumMacros; ++i)
    save_info["macro" + std::to_string(i + 1)] = "MACRO " + std::to_string(i + 1);
}

bool PresetSerializer::jsonToState(SynthBase* synth, std::map<std::string, String>& save_info, json data) {
  std::string version = data["synth_version"];
  flattenControls(data);

  if (data.value("format", 1) > PresetMigrations::kPresetFormat)
    return false; // saved by a newer Modulith

  int compare_feature_versions =
      PresetMigrations::compareFeatureVersionStrings(version, PresetMigrations::kFormatVersion);
  if (compare_feature_versions > 0)
    return false;

  int compare_versions = PresetMigrations::compareVersionStrings(version, PresetMigrations::kFormatVersion);
  if (compare_versions < 0 || data["settings"].count("sub_octave"))
    data = PresetMigrations::migrate(data);

  json settings = data["settings"];
  json modulations = settings["modulations"];
  json sample = settings["sample"];
  json wavetables = settings["wavetables"];
  json lfos = settings["lfos"];

  // Rack structure first, so extra instances' controls exist when values are applied.
  synth->applyEffectLayout(data);
  synth->applyGeneratorLayout(data);
  synth->applyModulatorLayout(data);
  loadControls(synth, settings);
  loadModulations(synth, modulations);
  synth->automationSlotsFromJson(data);
  loadSample(synth, sample);
  loadWavetables(synth, wavetables);
  loadLfos(synth, lfos);
  loadSaveState(save_info, data);
  synth->checkOversampling();

  return true;
}

String PresetSerializer::getAuthorFromFile(const File& file) {
  static constexpr int kMaxCharacters = 40;
  static constexpr int kMinSize = 60;
  FileInputStream file_stream(file);

  if (file_stream.getTotalLength() < kMinSize)
    return "";

  file_stream.readByte();
  file_stream.readByte();
  MemoryBlock author_memory_block;
  file_stream.readIntoMemoryBlock(author_memory_block, 6);

  char end_quote = file_stream.readByte();
  char colon = file_stream.readByte();
  char begin_quote = file_stream.readByte();
  if (author_memory_block.toString() != "author" || end_quote != '"' || colon != ':' || begin_quote != '"') {
    try {
      json parsed_json_state = json::parse(file.loadFileAsString().toStdString(), nullptr, false);
      return getAuthor(parsed_json_state);
    }
    catch (const json::exception& e) {
      return "";
    }
  }

  MemoryBlock name_memory_block;
  file_stream.readIntoMemoryBlock(name_memory_block, kMaxCharacters);
  String name = name_memory_block.toString();

  if (!name.contains("\""))
    return name.toStdString();

  StringArray tokens;
  tokens.addTokens(name, "\"", "");

  return tokens[0];
}

String PresetSerializer::getStyleFromFile(const File& file) {
  static constexpr int kMinSize = 5000;
  FileInputStream file_stream(file);

  if (file_stream.getTotalLength() < kMinSize)
    return "";

  MemoryBlock style_memory_block;
  file_stream.readIntoMemoryBlock(style_memory_block, kMinSize);

  StringArray tokens;
  tokens.addTokens(style_memory_block.toString(), "\"", "");
  bool found_style = false;
  for (String token : tokens) {
    if (found_style && token.trim() != ":")
      return token;
    if (token == "preset_style")
      found_style = true;
  }

  return "";
}

std::string PresetSerializer::getAuthor(json data) {
  if (data.count("author"))
    return data["author"];
  return "";
}

std::string PresetSerializer::getLicense(json data) {
  if (data.count("license"))
    return data["license"];
  return "";
}

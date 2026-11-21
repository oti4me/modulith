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
//   modulith-ui-snapshot <out.png> [patch.modulith]
// Without a patch it builds a demo patch (two generators with inserts, two lanes, master
// effects, modulators and routings) through the patch editor. Also a smoke test: it
// exercises every panel type's construction, layout and painting.

#include "main_editor.h"

#include <iostream>

int main(int argc, char* argv[]) {
  juce::ScopedJuceInitialiser_GUI gui;
  if (argc < 2) {
    std::cerr << "usage: modulith-ui-snapshot <out.png> [patch.modulith]\n";
    return 2;
  }

  modulith::patch::EngineHost host;
  modulith::patch::PatchEditor& editor = host.editor();
  if (argc > 2) {
    juce::File file(juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]));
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
  }
  host.prepare(48000.0);
  host.idle();

  modulith::ui2::UiContext context(host, [&host](int) { });
  modulith::ui2::MainEditor main(context);
  main.setSize(modulith::ui2::MainEditor::kDefaultWidth, modulith::ui2::MainEditor::kDefaultHeight);
  juce::Image image = main.createComponentSnapshot(main.getLocalBounds(), true, 1.0f);

  juce::File out(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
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

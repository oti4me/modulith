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

#include "border_bounds_constrainer.h"
#include "full_interface.h"
#include "load_save.h"
#include "synth_gui_interface.h"

void BorderBoundsConstrainer::checkBounds(Rectangle<int>& bounds, const Rectangle<int>& previous,
                                          const Rectangle<int>& limits,
                                          bool stretching_top, bool stretching_left,
                                          bool stretching_bottom, bool stretching_right) {
  border_.subtractFrom(bounds);
  double aspect_ratio = getFixedAspectRatio();

  // Run JUCE's checks without the aspect ratio, then apply the ratio ourselves. JUCE
  // re-centres or re-anchors the window after fixing the ratio; upstream patched that out
  // of JUCE so the window keeps the position the user is dragging from.
  setFixedAspectRatio(0.0);
  ComponentBoundsConstrainer::checkBounds(bounds, previous, limits,
                                          stretching_top, stretching_left,
                                          stretching_bottom, stretching_right);
  setFixedAspectRatio(aspect_ratio);

  if (aspect_ratio > 0.0 && !bounds.isEmpty()) {
    bool adjust_width = false;
    if ((stretching_top || stretching_bottom) && !(stretching_left || stretching_right))
      adjust_width = true;
    else if ((stretching_left || stretching_right) && !(stretching_top || stretching_bottom))
      adjust_width = false;
    else {
      double old_ratio = previous.getHeight() > 0 ? std::abs(previous.getWidth() / (double)previous.getHeight()) : 0.0;
      double new_ratio = std::abs(bounds.getWidth() / (double)bounds.getHeight());
      adjust_width = old_ratio > new_ratio;
    }

    if (adjust_width) {
      bounds.setWidth(roundToInt(bounds.getHeight() * aspect_ratio));
      if (bounds.getWidth() > getMaximumWidth() || bounds.getWidth() < getMinimumWidth()) {
        bounds.setWidth(jlimit(getMinimumWidth(), getMaximumWidth(), bounds.getWidth()));
        bounds.setHeight(roundToInt(bounds.getWidth() / aspect_ratio));
      }
    }
    else {
      bounds.setHeight(roundToInt(bounds.getWidth() / aspect_ratio));
      if (bounds.getHeight() > getMaximumHeight() || bounds.getHeight() < getMinimumHeight()) {
        bounds.setHeight(jlimit(getMinimumHeight(), getMaximumHeight(), bounds.getHeight()));
        bounds.setWidth(roundToInt(bounds.getHeight() * aspect_ratio));
      }
    }
  }

  Rectangle<int> display_area = Desktop::getInstance().getDisplays().getTotalBounds(true);
  if (gui_) {
    ComponentPeer* peer = gui_->getPeer();
    if (peer)
      peer->getFrameSize().subtractFrom(display_area);
  }

  if (display_area.getWidth() < bounds.getWidth()) {
    int new_width = display_area.getWidth();
    int new_height = std::round(new_width / aspect_ratio);
    bounds.setWidth(new_width);
    bounds.setHeight(new_height);
  }
  if (display_area.getHeight() < bounds.getHeight()) {
    int new_height = display_area.getHeight();
    int new_width = std::round(new_height * aspect_ratio);
    bounds.setWidth(new_width);
    bounds.setHeight(new_height);
  }

  border_.addTo(bounds);
}

void BorderBoundsConstrainer::resizeStart() {
  if (gui_)
    gui_->enableRedoBackground(false);
}

void BorderBoundsConstrainer::resizeEnd() {
  if (gui_) {
    LoadSave::saveWindowSize(gui_->getLogicalBounds().getWidth() / (1.0f * modulith::kDefaultWindowWidth));
    gui_->enableRedoBackground(true);
  }
}

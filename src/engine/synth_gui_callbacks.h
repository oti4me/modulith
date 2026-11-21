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

#include "common.h"

#include <string>

// What the engine tells the GUI. SynthBase only knows this interface; SynthGuiInterface
// (UI layer) implements it, so the engine does not depend on UI code.
class SynthGuiCallbacks {
  public:
    virtual ~SynthGuiCallbacks() = default;

    virtual void updateFullGui() = 0;
    virtual void updateGuiControl(const std::string& name, modulith::mono_float value) = 0;
    virtual void notifyChange() = 0;
    virtual void notifyFresh() = 0;
};

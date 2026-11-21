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

#include "interface_test.h"

// The dynamic FX rack in the real interface (S8/M1 step 4): rack edits rebuild the list and
// panels, new controls are reachable and modulatable, retired ones are unregistered, and
// random edits while the window renders do not crash.
class EffectsRackInterfaceTest : public InterfaceTest {
  public:
    EffectsRackInterfaceTest() : InterfaceTest("Effects Rack Interface") { }
    void runTest() override;
};

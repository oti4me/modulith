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

// Added oscillators in the real interface (S10): panels follow the synth, controls are
// reachable and modulatable, removal retires the panel, and add/remove while the window
// renders does not crash.
class GeneratorsInterfaceTest : public InterfaceTest {
  public:
    GeneratorsInterfaceTest() : InterfaceTest("Generators Interface") { }
    void runTest() override;
};

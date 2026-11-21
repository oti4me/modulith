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

// JUCE's MessageManager::stopDispatchLoop() on macOS starts AppKit periodic events to
// wake the run loop and never stops them. Running the dispatch loop again in the same
// process (as the interface tests do) then throws "Periodic events are already being
// generated". Upstream patched JUCE; we clear them from the test harness instead.
void stopPeriodicEventsBeforeDispatchLoop();

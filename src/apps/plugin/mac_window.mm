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

// macOS only: the plugin's window is the host's, with a system title bar. In dark mode the
// system draws a black hairline under that title bar; the editor's top bar is meant to meet
// the title bar without it (as the reference synth's window does).

#import <Cocoa/Cocoa.h>

// `native_view` is the editor's NSView (ComponentPeer::getNativeHandle()). Safe to call
// repeatedly, and before the view has a window (it then does nothing).
void modulithHideTitlebarSeparator(void* native_view) {
  NSView* view = (__bridge NSView*)native_view;
  NSWindow* window = view != nil ? view.window : nil;
  if (window == nil)
    return;
  if (@available(macOS 11.0, *)) {
    if (window.titlebarSeparatorStyle != NSTitlebarSeparatorStyleNone)
      window.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
  }
}

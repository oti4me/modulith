**An early testing build of Modulith @VERSION@.** Expect rough edges, and please report what you find in the [issues](https://github.com/oti4me/modulith/issues).

Read the [user manual](https://oti4me.github.io/modulith/) to get started.

### Downloads

| Platform | File | Contains |
|:--|:--|:--|
| macOS 12+ (Apple Silicon and Intel) | **`Modulith-@VERSION@-macOS.pkg`** (installer) | VST3, Audio Unit and standalone, for Modulith and Modulith FX |
| macOS, to place the files yourself | `Modulith-@VERSION@-macOS.zip` | The same, with an `INSTALL.txt` |
| Windows 10+ (experimental, untested) | `Modulith-@VERSION@-Windows.zip` | VST3 and standalone |
| Linux x86_64 (experimental, untested) | `Modulith-@VERSION@-Linux-x86_64.tar.gz` | VST3, LV2 and standalone, with an install script |

### macOS: installing

Open `Modulith-@VERSION@-macOS.pkg` and follow the installer. It puts each plugin in its folder (for all users, or for you only) and the standalone apps in Applications. **Customize** leaves out any you don't want. Then restart your music software or rescan its plugins.

The installer is not signed with an Apple Developer ID yet, so the first time macOS says it can't be opened. Click **Done**, open **System Settings > Privacy & Security**, and click **Open Anyway** next to the message about the installer. Nothing else needs allowing: what the installer puts in place opens normally.

If you use the zip instead, see its `INSTALL.txt`; files copied by hand need the Terminal command it gives.

### Linux: installing

Unpack `Modulith-@VERSION@-Linux-x86_64.tar.gz` and run `./install.sh` inside it. It puts the VST3 and LV2 plugins and the standalone apps in your home folder and adds them to your applications menu (`sudo ./install.sh --system` installs for every user; `--uninstall` removes it). It needs glibc 2.35 or later: Ubuntu 22.04, Debian 12, Fedora 36 or newer.

### Windows: installing

See the `INSTALL.txt` in the download.

### The sampled pianos

Two factory presets play a recorded piano that is not in these downloads (about 33 MB). See [The sampled pianos](https://oti4me.github.io/modulith/manual/getting-started.html#the-sampled-pianos) in the manual.

Modulith is free software under the GNU General Public License, version 3 or later.

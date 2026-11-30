**An early testing build of Modulith @VERSION@.** Expect rough edges, and please report what you find in the [issues](https://github.com/oti4me/modulith/issues).

Read the [user manual](https://oti4me.github.io/modulith/) to get started.

### Downloads

| Platform | File | Contains |
|:--|:--|:--|
| macOS 12+ (Apple Silicon and Intel) | `Modulith-@VERSION@-macOS.zip` | VST3, Audio Unit and standalone, for Modulith and Modulith FX |
| Windows 10+ (experimental, untested) | `Modulith-@VERSION@-Windows.zip` | VST3 and standalone |
| Linux x86_64 (experimental, untested) | `Modulith-@VERSION@-Linux-x86_64.tar.gz` | VST3, LV2 and standalone |

Each download has an `INSTALL.txt` saying where the files go.

### macOS: allowing it to open

These builds are not signed with an Apple Developer ID, so macOS blocks them the first time. After copying the plugins, run this once in Terminal:

```bash
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Modulith*.vst3 ~/Library/Audio/Plug-Ins/Components/Modulith*.component
```

For the standalone app, open it once, then click **Open Anyway** in System Settings > Privacy & Security.

### The sampled pianos

Two factory presets play a recorded piano that is not in these downloads (about 33 MB). See [The sampled pianos](https://oti4me.github.io/modulith/manual/getting-started.html#the-sampled-pianos) in the manual.

Modulith is free software under the GNU General Public License, version 3 or later.

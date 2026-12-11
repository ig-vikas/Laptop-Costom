# Laptop Custom

Open **Laptop Custom.exe** and turn on **Enable radial menu**. Close settings, press **Win+D**, and hover over the center icon above the bottom-left corner of the primary desktop. Move onto a category, then click an outer command. Move away or press Esc to dismiss the fan. Right-click the center or click the tray icon to open settings again.

With the menu enabled, closing settings leaves one launcher process. Switching to another app hides the launcher and collapses the fan. With the menu off, closing settings exits the process. **Exit for this session** in the tray menu closes the launcher and preserves your enable preference.

## Themes and editing

**Device controls.** Hover over **Device** to see the laptop's current settings. Drag **Volume** or **Brightness** along its track, or click a point on the track to jump to that percentage. Volume follows the default multimedia output. Brightness controls the active laptop panel and uses the levels its driver supports. Click **Bluetooth** or **Wi-Fi** to switch the radio on or off. **Switching** means Windows is processing the request. Windows may ask for radio access on first use. If a control shows **Settings**, click it to open its Windows settings page. Turning Wi-Fi off disconnects the current Wi-Fi connection.

The Device wedges follow their built-in actions when renamed or reordered. **Sound output** still opens Sound settings. The editor preview shows sample levels. With **Preferences → Preview commands only** enabled, the desktop sliders and buttons can be tried without changing the laptop. Device state refreshes only while a category containing these controls is open.

In **Themes**, choose **Luffy / Straw Hat** or **Black Panther**, then **Apply**. Straw Hat unfolds into a painted island anchorage with Luffy aboard the Going Merry. Bamboo ribs cross the island and sea, handwritten paper labels identify commands, and a gold hat with a red ribbon sits at the hinge. The landscape loads only for an expanded fan or the editor preview. Black Panther pairs the supplied mask artwork with violet accents and dark panels. Each theme has eight editable colors and its own center icon. Importing an image stores a 160 × 160 thumbnail in your profile. The launcher draws a small cached icon while idle.

In **Menu editor**, select a wedge or choose its name in the list. Change its label, icon, color, action, or shortcut hint. Add or remove wedges with the plus and minus buttons. Use the arrows or drag one wedge onto another on the same ring to change the order. Apps, Files, Windows, Device and Modes start with five commands each.

To choose another app by name, go to **Menu editor → Apps → Add app**. Search the Windows apps list, select a result, and click **Choose → Apply**. To change an existing wedge, select its command and use **Replace app**. **Browse for app** accepts a portable executable or shortcut. Each category supports up to eight commands.

Actions can open an app, file, folder, website or Windows feature, send a key combination, or run a sequence. Sequence entries use one action per line, up to twelve. In **Menu editor → Modes**, choose **New mode** or select an existing mode and choose **Edit mode**. Name the mode, use **Add step** to choose installed apps, files, folders, websites, Windows actions or key combinations, and arrange them with **Move up** or **Move down**. Click **Use mode**, then **Apply**. The step editor also supports replacing and removing individual steps. Custom steps accept forms such as `keys:Win+V`, `file:C:\Tools\Example.exe`, `folder:%USERPROFILE%\Downloads`, and `web:https://example.com`. Apps and protocols use the Windows associations on your laptop.

**Layout** and **Behavior** control size, spacing, offsets, label orientation, delays, and animation. **Preferences** offers command preview, optional startup at sign-in, profile import/export, and restore defaults. Each of the five tabs has a reset button at the top right. **Reset menu** restores the original categories and commands, including Apps and Modes. **Reset both themes** restores the colors and center icons for both themes and keeps your current theme selected. **Restore theme** resets only the selected theme. **Reset layout**, **Reset behavior**, and **Reset preferences** each restore the controls on their own tab. **Restore all defaults** in Preferences resets the full profile. These changes take effect with **Apply**. **Revert** discards all pending edits. The master enable switch saves immediately. Turning it off removes the app's optional sign-in entry.

Settings live in `%LOCALAPPDATA%\Laptop Custom\settings.json`. The app also reads the earlier one-switch profile. A failed save retains the previous file. Import stages a profile for review and preserves the local sign-in choice.

## Build and test

Use Visual Studio 2022 with the C++ desktop tools, a Windows SDK with C++/WinRT and CMake. Build on x64 Windows with Explorer running for the live tests.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release -V
cmake --install build --config Release --prefix out
```

From the build directory, run the live desktop-switch check below. It briefly shows the desktop and restores the previous windows, using a temporary profile. The optional `--pointer` test also moves the cursor.

```powershell
.\Release\LifecycleTests.exe ".\Release\Laptop Custom.exe" --switch
```

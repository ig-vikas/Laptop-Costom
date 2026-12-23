# Laptop Custom

![Laptop Custom for Windows, showing the Straw Hat radial menu](docs/images/hero.png)

Laptop Custom puts your apps, folders, shortcuts, and laptop controls in a **radial menu on the Windows desktop**. Hover over the icon to open the menu, then move through its categories to reach a command. The menu collapses and hides when you switch to another app.

[Get it running](#get-it-running) · [Explore the themes](#themes) · [Make it yours](#make-it-yours) · [Performance](#performance) · [Build and test](#build-and-test)

## What you can do

| Menu | What opens |
| :--- | :--- |
| **Apps** | Launch your default browser or apps you add from the installed-app picker. |
| **Files** | Jump to Downloads, Documents, or a folder you choose. |
| **Windows** | Open Task Manager, clipboard history, Task View, and other Windows controls. |
| **Device** | Adjust volume and brightness, toggle Wi-Fi and Bluetooth, or open Sound settings. |
| **Modes** | Start a routine with up to 12 actions. Open an editor, a project folder, and a reference page from one wedge. |

## Themes

![Straw Hat in warm gold and turquoise beside Black Panther in violet and charcoal](docs/images/themes.png)

- **Straw Hat** pairs handwritten labels and an illustrated seascape with a gold hat at the center.
- **Black Panther** uses violet accents, dark wedges, and a mask icon.

Pick a theme under **Themes → Apply**. You can change its eight colors and import a center icon of your own.

## Laptop controls

![Device wedges showing Bluetooth off, Wi-Fi on, and sliders for brightness and volume](docs/images/device-controls.png)

Drag a slider or click its track to change the level. Brightness uses the levels supported by the active laptop display. Windows may ask for permission to change radio states. If the system can't provide a control directly, select **Settings** in that wedge to open the corresponding Windows page.

![The Straw Hat Device menu open in the lower-left corner of a Windows desktop with a Black Panther wallpaper](docs/images/desktop.png)

*The Device menu on the Windows desktop with the Straw Hat theme enabled.*

## Get it running

**Requirements** · Windows 10 or 11 (x64), Visual Studio 2022 with **Desktop development with C++**, a Windows SDK with C++/WinRT, Git, and CMake 3.21 or newer.

```powershell
git clone https://github.com/ig-vikas/Laptop-Costom.git
Set-Location Laptop-Costom
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
cmake --install build --config Release --prefix out
& '.\out\Laptop Custom.exe'
```

1. Turn on **Enable radial menu** in the app.
2. Close settings and press **Win+D** to show the desktop.
3. Hover over the center icon at the bottom left. Move onto a category and click a command.
4. Right-click the center icon or open the app from the system tray to edit your setup.

Move away or press **Esc** to dismiss the open menu. Turn off **Enable radial menu** and close settings to exit the app. The tray also offers **Exit for this session**, which keeps your saved enable preference.

## Make it yours

![Laptop Custom’s Menu editor showing command fields, app picker buttons, and a live radial preview](docs/images/menu-editor.png)

- **Edit the menu.** Select a wedge in the preview or pick it from the list. Edit its name, icon, color, shortcut hint, and action. Drag wedges on the same ring to reorder them.
- **Choose apps and actions.** Use **Add app** or **Replace app** to search installed apps. A wedge can also open a file, folder, or website, send a key combination, or run a built-in Windows action.
- **Create a mode.** Choose **Modes → New mode**. Add your steps, arrange them in order, then choose **Use mode → Apply**.
- **Tune the launcher.** Adjust its size, position, hover delay, and animations in **Layout** and **Behavior**. Each tab has its own reset button.
- **Save a profile.** Use **Preview commands only** to explore the menu without running actions. Export or import a JSON profile under **Preferences**. Click **Apply** when you're happy with the preview.

## Performance

Laptop Custom **1.3.0** used **24.3 MiB total resident RAM** in three idle samples on Windows 11 (build 26300), with the Straw Hat theme enabled, the menu collapsed, and settings closed.

| Memory counter | Idle reading |
| :--- | ---: |
| Total working set (private and shared RAM) | 24.3 MiB |
| Private working set (RAM exclusive to Laptop Custom) | 3.1 MiB |
| Private committed memory | 4.5 MiB |

These readings come from one laptop. Memory use varies with Windows, the active theme, and whether the menu or editor is open.

- **Native rendering.** A single Win32 process uses Direct2D and DirectWrite for the menu and settings.
- **Cached icon.** The collapsed launcher reuses a small bitmap. The expanded menu allocates its drawing surface and loads theme artwork on demand, then releases those resources when it closes.
- **Event-driven idle.** The launcher waits for Windows input and window events. It stops its animation timer when a transition finishes.
- **On-demand device updates.** Device controls refresh while their wedges are visible, and rapid slider changes are combined before reaching the hardware.
- **Complete shutdown.** Turn the radial menu off and close settings to exit the launcher process.

## Build and test

```powershell
ctest --test-dir build -C Release --output-on-failure
```

The suite covers [radial geometry and rendering](tests/radial.cpp) and [launcher lifecycle and settings](tests/lifecycle.cpp), including the app picker, custom modes, and tab resets.

<details>
<summary>Interactive desktop check and profile location</summary>

Run this from the repository root in an unlocked Windows desktop session with Explorer running.

```powershell
Push-Location build
try {
    & '.\Release\LifecycleTests.exe' '.\Release\Laptop Custom.exe' --switch
} finally {
    Pop-Location
}
```

The test briefly shows the desktop, checks that the radial menu stays off other apps, and restores the previous windows. It uses a temporary profile.

Settings and custom folder shortcuts are saved in your local Windows profile. The built-in folder shortcuts resolve against the current Windows account. Keep personal profile exports on your device, since they can include file and folder paths you selected. The **Start at sign-in when enabled** option is under **Preferences**.

</details>

---

*Straw Hat and Black Panther are unofficial fan themes. Laptop Custom is an independent project.*

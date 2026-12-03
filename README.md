# Matrix Rain for Windows

A native Windows screen saver with green digital rain. Streams drift at different speeds, lose characters as they fade, and come back on their own schedule. Each monitor gets its own animation.

![Green streams falling on a black background in Matrix Rain](docs/matrix-rain.png)

## Try it

On 64-bit Windows, extract the release ZIP into a folder you intend to keep. Run `Preview.cmd` for a windowed preview (Esc to exit) or `Test all monitors.cmd` for full screen (mouse or key to exit). Use `Settings.cmd` to adjust speed, density, character size, brightness, glow and how often streams dissolve. Close and reopen the preview after saving.

Run `Install.cmd` only if you want Windows to select Matrix Rain as your screen saver. Set the wait time in Screen Saver Settings and click **Apply**. Windows manages when it starts and whether it asks you to sign in again. Keep the extracted folder in place: Windows runs the `.scr` from there, and the saver writes its appearance settings to `Matrix Rain.ini` in the same folder. Choose a folder you can write to.

## Build from source

Install a 64-bit MinGW-w64 toolchain with `g++` and `windres` on `PATH`. Run `./Build.ps1` from PowerShell. It builds `Matrix Rain.scr` and an identical `Matrix Rain.exe` used by the preview and settings launchers. Building does not install the saver. No network connection or separate runtime is needed to run the built program.

The renderer uses Win32 and OpenGL with an elapsed-time animation loop targeting 60 fps. Quick rendering smoke test from PowerShell: `Start-Process -FilePath '.\Matrix Rain.exe' -ArgumentList '/test','20' -Wait`. It writes `verification.txt` and captures frames beside the executable. This test uses a hidden window and does not verify visible smoothness or multi-monitor presentation.

The visual reference was Monroe Williams's [Matrix screensaver for Mac](https://github.com/monroewilliams/MatrixDownload). This Windows implementation uses its own code and does not bundle the reference project's files.

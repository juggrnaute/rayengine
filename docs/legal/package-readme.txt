RayEngine - read me first

RayEngine is a game engine that renders with path tracing: light is traced the
way it travels, in real time. It is free: licensed under the Apache License 2.0
(LICENSE.txt and NOTICE.txt, beside this file), with no warranty.


WHAT YOU NEED

- Windows 10 or 11, 64-bit.
- A graphics card with hardware ray tracing (NVIDIA RTX, AMD Radeon RX 7000 or
  9000, Intel Arc).
- A graphics driver with Shader Model 6.10. This is new (December 2026) and most
  computers don't have it yet:
  - NVIDIA: developer driver 635.05, which needs a free NVIDIA Developer
    Program account to download. The regular Game Ready and Studio drivers
    don't have it yet.
    https://developer.nvidia.com/downloads/assets/secure/geforce-drivers/635.05_gameready_win11_win10-dch_64bit_international.exe
  - AMD: AMD Software: Agility SDK Retail Edition 26.20.12.04.
    https://www.amd.com/en/resources/support-articles/release-notes/RN-RAD-MS-AGILITY-SDK-26-20-12-04.html
  - Intel: Intel Graphics Beta Feature Driver 32.0.101.9261.
    https://www.intel.com/content/www/us/en/download/934191/Intel-Graphics-Beta-Feature-Driver.html
- Only to write a game's code: Visual Studio (the free Community edition is
  fine) with "Desktop development with C++" ticked in its installer. Everything
  else works without it.


GETTING STARTED

1. Unzip this folder anywhere (not inside Program Files).
2. Run RayEngine.exe.
3. Help > Documentation opens the guide: a first hour with the editor, every
   control, and every keyboard shortcut.


IF SOMETHING GOES WRONG

- If it won't start, it says why; a driver without Shader Model 6.10 is the
  usual reason.
- Every run writes a log file: Help > Show Log File, or
  %LOCALAPPDATA%\RayEngine\Logs\Editor.log (the run before is
  Editor-previous.log).
- Send problems to rayengine@proton.me, with the log file and, if you can, a
  screenshot.


CONTACT

Questions, bug reports and feedback: rayengine@proton.me

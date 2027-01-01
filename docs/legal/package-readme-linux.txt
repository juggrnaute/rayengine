RayEngine for Linux - read me first

RayEngine is a game engine that renders with path tracing: light is traced the
way it travels, in real time. It is free: licensed under the Apache License 2.0
(LICENSE.txt and NOTICE.txt, beside this file), with no warranty.

The Linux version is new and has been tried on very few machines. Please tell
us how it goes, whichever way it goes.


WHAT YOU NEED

- 64-bit Linux, with glibc 2.38 or later (Ubuntu 24.04, Fedora 39 or later).
- A graphics card with hardware ray tracing and a Vulkan driver that offers it
  (ray tracing pipelines and ray queries).
- The denoiser, RayDenoiser, also needs cooperative matrices: NVIDIA's driver
  has them, and Mesa's for AMD Radeon RX 7000 and 9000 cards. Its network has
  been run on Linux on an AMD card (RX 7000 generation, Mesa's driver). Without
  cooperative matrices the engine runs, and its picture stays noisy.
- DLSS Ray Reconstruction, on an NVIDIA RTX card with NVIDIA's own driver (580
  or newer): Edit > Graphics Settings > Install DLSS.
- For File > Open Project's folder picker: zenity, or kdialog on KDE. Most
  desktops have one. Without it you type the path.
- Only to write a game's code: a C++20 compiler, CMake and Ninja or Make.


GETTING STARTED

1. Unzip this folder anywhere you can write to.
2. Run ./RayEngine in it.
3. Help > Documentation opens the guide: a first hour with the editor, every
   control, and every keyboard shortcut.


IF SOMETHING GOES WRONG

- Start it from a terminal: if it won't start, it says why there.
- Every run writes a log file, crash reports included: Help > Show Log File
  shows where it is (the run before is Editor-previous.log).
- Send problems to rayengine@proton.me, with the log file, your graphics card
  and driver version and, if you can, a screenshot.


CONTACT

Questions, bug reports and feedback: rayengine@proton.me

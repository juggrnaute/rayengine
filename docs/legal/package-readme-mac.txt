RayEngine for Mac - read me first

RayEngine is a game engine that renders with path tracing: light is traced the
way it travels, in real time. It is free: licensed under the Apache License 2.0
(LICENSE.txt and NOTICE.txt, beside this file), with no warranty.

The Mac version is new and has been tried on very few machines. Please tell us
how it goes, whichever way it goes.


WHAT YOU NEED

- A Mac with an M3 chip or newer.
- macOS 26 or later.
- Only to write a game's code: Apple's compiler (type xcode-select --install in
  Terminal) and CMake (cmake.org, or Homebrew's).


GETTING STARTED

1. Move RayEngine to your Applications folder.
2. Open it. macOS says it can't check it: RayEngine isn't registered with
   Apple, which costs its makers a yearly fee. Press Done.
3. Open System Settings > Privacy & Security, scroll down to the message about
   RayEngine, press Open Anyway, and confirm. That is needed once for each
   version you download.
4. Help > Documentation opens the guide: a first hour with the editor, every
   control, and every keyboard shortcut.


IF SOMETHING GOES WRONG

- Every run writes a log file, crash reports included: Help > Show Log File
  shows where it is (the run before is Editor-previous.log).
- Send problems to rayengine@proton.me, with the log file, your Mac's model and
  macOS version and, if you can, a screenshot.


CONTACT

Questions, bug reports and feedback: rayengine@proton.me

// RayEngine - gives a file an icon in Finder: osascript -l JavaScript MacFileIcon.js <file> <picture>
// For the plain programs of a development build, which have no app to hold one (a package's icon is RayEngine.app's).
// Kept beside the file's contents, not in them, so the program and its signature are unchanged.
ObjC.import('AppKit');
function run(argv) {
    const icon = $.NSImage.alloc.initWithContentsOfFile(argv[1]);
    if (icon.isNil() || !$.NSWorkspace.sharedWorkspace.setIconForFileOptions(icon, argv[0], 0))
        return 'No Finder icon for ' + argv[0] + ' (the program itself is fine).';
}

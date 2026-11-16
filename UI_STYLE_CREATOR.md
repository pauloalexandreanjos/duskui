# DuskUI Style Creator checkpoints

- [x] Inspect DuskUI controls, style schema, renderer, and SDL file dialog API.
- [x] Add reusable JSON document parsing and writing for resource editing.
- [x] Build the file selection view with a native JSON file picker and typed path.
- [x] Build the editor view: style list, selected highlight, live preview, property form.
- [x] Add new style dialog and font management form.
- [x] Save edits to the selected JSON file with a temporary file and atomic rename.
- [x] Build, run automated checks, and verify all demo executables still build.

The creator uses basic solid colors for its own interface. Its editable document follows [the resource schema](docs/UI_SCHEMA.md).

Run `build/duskui_style_creator` to choose a file, or pass its path as the first argument. The editor writes the selected file when **Save** is clicked. Fonts use paths relative to that file; the font form can create, update, and remove unreferenced fonts, and choose the default font. The property panel scrolls to show all state colors.

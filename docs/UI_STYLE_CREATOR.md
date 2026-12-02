# DuskUI Style Creator checkpoints

Checkbox styles can use a solid background with an editable mark color, or a sprite or nine-slice background with an optional check mark sprite. The preview starts checked and can be toggled to inspect both states.

- [x] Inspect DuskUI controls, style schema, renderer, and SDL file dialog API.
- [x] Add reusable JSON document parsing and writing for resource editing.
- [x] Build the file selection view with a native JSON file picker and typed path.
- [x] Build the editor view: style list, selected highlight, live preview, property form.
- [x] Add new style dialog and font management form.
- [x] Save edits to the selected JSON file with a temporary file and atomic rename.
- [x] Build, run automated checks, and verify all demo executables still build.
- [x] Show project fonts in a selectable list and keep font errors inside the dialog.
- [x] Add project sprite management with create, edit, delete, and reference checks.

The creator uses basic solid colors for its own interface. Its editable document follows [the resource schema](docs/UI_SCHEMA.md).

After building with the `vcpkg` preset, run `build/vcpkg/duskui_style_creator` to choose a file, or pass its path as the first argument. Click **New Project** to choose a path and create an empty UI resource JSON file; the editor opens it immediately. The editor writes the selected file when **Save** is clicked. **Fonts** lists the project fonts and lets you add, edit, remove, and choose the default font. Browse for a font file; the picker starts in `assets/fonts`, and files selected elsewhere are copied there. Font paths are relative to the UI JSON file. **Sprites** lists the project sprites and lets you add, edit, and remove sprite definitions. Browse for a sprite definition JSON file; the picker starts in `assets/sprites`, and files selected elsewhere are copied there. The animation menu lists the states in the selected file, and a blank name is filled from `texture.name`. Definition paths in the UI JSON resolve from its directory, or `assets/sprites` for the bundled demo. A font or sprite referenced by a style cannot be deleted. The property panel scrolls to show all state colors.

The project picker has a **Cancel** button. It closes the application before a project is opened, or returns to the current editor when reached through the editor's **Open** button.

Clicking **Save** in the editor opens a confirmation dialog showing the project file name. **Cancel** keeps the current edits in memory; **Save** writes them to the file.

The builder's own dark theme is defined in `assets/ui/style_creator_theme.json`. It provides separate styles for panels, dialogs, buttons, text fields, and menus. Button styles define distinct hover and focus colors.

For a solid combo style, edit the four **Arrow RGBA** fields to color its down arrow. For a sprite or nine-slice combo style, choose an imported sprite from **Indicator**, or select **(none)**. The live preview shows the indicator at the right edge of the closed combo.

The combo's popup list uses plain rectangles and the style's text font/color.
Its background sprite and indicator appear only on the main control.

For a nine-slice style, the preview shows the source sprite with orange slice guides above the styled component. The style creator draws the four guides directly with DuskGPU rectangles after DuskUI submits its commands, clipped to the source sprite preview; they are not UI containers. The guides move as you edit the `slice` values, and the component below uses the current `slice` and `dest` values.

Sprite and nine-slice button styles require a Standard sprite. Hover, pressed,
focused, and disabled can each select another imported sprite, `(HSV filter)`,
or `(standard)` to use the Standard sprite unchanged. An HSV state exposes
`hueShift` in degrees (including negative shifts), plus nonnegative `saturation`
and `brightness` multipliers. Values above 1 increase saturation or brightness;
0 saturation gives grayscale. The preview uses the same filters as the loaded
application, and saving preserves filter objects alongside sprite-name states.
Nine-slice states share the style's `slice` and `dest` values. In JSON, the
Standard sprite is `sprite`, with optional states such as
`"states": {"hover": {"type": "hsv", "hueShift": 120}, "pressed": "pressedSkin"}`.

Button styles expose **Icon normal/hover/pressed/focused/disabled RGBA** fields.
These multiply icon artwork without drawing a background; use white artwork
for freely chosen colors. The editor saves the optional `iconColors` object.
Styles without this object retain their original icon colors and disabled
grayscale behavior.

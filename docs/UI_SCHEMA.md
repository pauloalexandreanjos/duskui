# UI resource JSON schema

A UI JSON file defines resources and reusable styles. Views, elements, placements, actions, and the initial view are created in C++.

## Top level

| Field | Type | Meaning |
| --- | --- | --- |
| `fonts` | object | Named font definitions. Optional. |
| `defaultFont` | string | Name of the default font in `fonts`. Optional. |
| `sprites` | object | Named sprite definitions. Optional. |
| `styles` | object | Styles grouped by component type. Optional. |

Unknown fields are errors. `loadUIJson` returns font IDs, resource IDs, and style IDs in `JsonDocument`. A renderer is required when `fonts` or `sprites` contains entries.
Use `JsonLoadOptions::resourcePrefix` when loading multiple files into the same renderer; document names are unchanged while renderer names stay unique.

## Fonts and sprites

```json
{
  "fonts": {
    "body": {
      "path": "../../external/duskgpu/assets/AvQest.ttf",
      "fontsize": 22
    },
    "editable": {
      "path": "../../external/duskgpu/assets/AvQest.ttf",
      "fontsize": 18,
      "generateGlyphs": true
    }
  },
  "defaultFont": "body",
  "sprites": {
    "skin": {
      "definition": "window_skin.json",
      "animation": "idle"
    }
  }
}
```

Font `path` is relative to the UI JSON file and `fontsize` must be positive. Only one font may use `generateGlyphs: true`; inputs and textboxes need this font for editable text. An input style's `font`, when present, must name that glyph font. `defaultFont` must name a defined font. When omitted, the loader chooses the alphabetically first font without `generateGlyphs`, or the glyph font if it is the only one.

A sprite `definition` path is relative to the UI JSON file, or to `JsonLoadOptions::spriteDirectory` when supplied. `animation` must name a state in that sprite definition. Sprite names can be referenced by styles or passed to `createImage` in C++.

## Component style groups

`styles` contains the groups `button`, `checkbox`, `window`, `container`, `label`, `input`, `combo`, `image`, and `scrollbar`. Each group maps arbitrary style names to definitions. Group names and style names are separate: a `button` style named `primary` is accessed as `document.styles.at("button").at("primary")`.

Textboxes reuse styles from the `input` group; no `textbox` style group is needed.

Every style uses the same paint fields:

| Field | Type | Meaning |
| --- | --- | --- |
| `type` | string | Required: `none`, `solid`, `sprite`, or `nine_slice`. |
| `color` | RGBA array | Required for `solid`; four numbers from 0 to 1. |
| `sprite` | string | Required for `sprite` and `nine_slice`; names an entry in `sprites`. |
| `slice` | four numbers | Required for `nine_slice`; nonnegative source border widths. |
| `dest` | four numbers | Required for `nine_slice`; nonnegative destination border widths. |
| `font` | string | Optional font name for `button`, `label`, `input`, or `combo`. |
| `textColor` | RGBA array | Optional text color for those same text components; defaults to white. |
| `states` | object | Optional color overrides for a solid control, or sprite names / HSV filters for a sprite or nine-slice `button`. |
| `indicatorColor` | RGBA array | Optional color of the two-line down arrow on a solid `combo`; defaults to white. |
| `indicatorSprite` | string | Optional named sprite drawn at the right of a `sprite` or `nine_slice` `combo`. |
| `markColor` | RGBA array | Optional checked mark color for a solid `checkbox`; defaults to white. |
| `markSprite` | string | Optional named checked mark sprite for a `sprite` or `nine_slice` `checkbox`. |

`none` has no painted background. `solid` uses `color`. `sprite` draws the named sprite over the component rectangle. `nine_slice` cuts the sprite into a 3 × 3 grid; it also requires `sprite` to identify the source image. The `slice` and `dest` arrays are ordered **left, right, top, bottom**. `slice` uses source sprite pixels; `dest` uses logical destination units. Each destination border with value `0` uses the corresponding source border width. Borders shrink proportionally if the destination is too small. Image styles are optional: an image without a style draws the resource supplied to `createImage`; an image with a `none` style draws nothing.

For a solid `button`, `checkbox`, `input`, or `combo`, `states` may contain `normal`, `hover`, `pressed`, `focused`, and `disabled` as RGBA arrays. Missing states use the base `color`. For a sprite or nine-slice `button`, `states` may contain `hover`, `pressed`, `focused`, and `disabled` as sprite names or HSV filter objects; missing states use the base `sprite`. Other sprite and nine-slice styles use the same background image in every state.

Each button state independently selects a sprite name or an object with
`"type": "hsv"`. HSV filters reuse the base sprite's current animation frame;
they do not allocate another texture or change the caption or icon. Nine-slice
filters apply to all nine patches using the existing `slice` and `dest` values.
Disabled takes precedence over pressed, hover, and focused, in that order.

| HSV field | Default | Meaning |
| --- | --- | --- |
| `type` | required | Must be `"hsv"`. |
| `hueShift` | `0` | Finite hue offset in degrees; negative values are allowed and wrap at 360. |
| `saturation` | `1` | Finite, nonnegative saturation multiplier; `0` produces grayscale. |
| `brightness` | `1` | Finite, nonnegative HSV value multiplier; `1.2` increases brightness by 20%. |

Final saturation and brightness are clamped to `[0, 1]`; texture alpha is
preserved. Unknown fields, unsupported types, and invalid numbers are errors.
Filter objects are supported only for sprite and nine-slice button states.

```json
"states": {
  "hover": {"type": "hsv", "hueShift": 120},
  "pressed": {"type": "hsv", "brightness": 1.2},
  "focused": "focusSkin",
  "disabled": {"type": "hsv", "saturation": 0}
}
```

Combo popup options always use solid rectangles with the style's normal,
hover, pressed and focused colors and its text color/font. Sprite and nine-slice
backgrounds and arrow indicators appear only on the main combo control, never
on individual options. A selected option uses the focused color unless it is
highlighted or pressed.

A checked solid checkbox draws a centered box with half the width and height of its background, using `markColor`. A checked sprite or nine-slice checkbox draws `markSprite` in the same area when provided. Set `Style::checkboxMarkColor` or `Style::checkboxMarkResource` in C++.

Solid combo styles draw a small down arrow on the right, including when `indicatorColor` is omitted. Sprite and nine-slice combo styles draw an indicator only when `indicatorSprite` names a sprite from the top-level `sprites` object. Sprite indicators fit within the control's height minus 8 logical units (also limited by its width minus 8), preserving the current frame's aspect ratio. This keeps padded sprite frames visible rather than shrinking them to the solid arrow's 12-unit size. Solid arrows and texture resources with unspecified source dimensions use a square of at most 12 logical units. Indicators are centered vertically with a 4-unit right inset, and selected text is clipped before them. `indicatorColor` is valid only for a solid combo; `indicatorSprite` is valid only for a sprite or nine-slice combo. Code-defined styles can set `Style::comboIndicatorColor` and `Style::comboIndicatorResource`.

```json
{
  "styles": {
    "button": {
      "solidButton": {
        "type": "solid",
        "color": [0.18, 0.23, 0.32, 1],
        "states": {
          "hover": [0.34, 0.5, 0.72, 1],
          "pressed": [0.12, 0.3, 0.48, 1]
        },
        "font": "body",
        "textColor": [1, 1, 1, 1]
      },
      "spriteButton": {
        "type": "sprite",
        "sprite": "skin",
        "font": "body"
      },
      "nineSlicedButton": {
        "type": "nine_slice",
        "sprite": "skin",
        "slice": [16, 16, 16, 16],
        "dest": [24, 24, 24, 24]
      }
    },
    "window": {
      "main": {
        "type": "nine_slice",
        "sprite": "skin",
        "slice": [16, 16, 16, 16],
        "dest": [24, 24, 24, 24]
      }
    },
    "combo": {
      "solidControl": {
        "type": "solid",
        "color": [0.18, 0.23, 0.32, 1],
        "indicatorColor": [1, 0.8, 0.2, 1]
      },
      "spriteControl": {
        "type": "sprite",
        "sprite": "skin",
        "indicatorSprite": "skin"
      }
    },
    "scrollbar": {
      "track": {"type": "solid", "color": [0.08, 0.09, 0.12, 1]},
      "thumb": {"type": "sprite", "sprite": "skin"}
    }
  }
}
```

A scrollbar has a track and a thumb. Define each as an ordinary style in the `scrollbar` group, then assign them with `ui.setScrollbarStyles(container, track, thumb)` or `ui.setComboScrollbarStyles(combo, track, thumb)`. Either part may be solid, sprite, or nine-slice. A scrollable component without assigned scrollbar styles uses the built-in solid track and thumb. Its width and thumb length still come from UI layout; the style changes how those rectangles are drawn.

Other styles are attached in C++ with `setButtonStyle`, `setContainerStyle`, `setLabelStyle`, `setInputStyle`, `setComboStyle`, and `setImageStyle`. `window` is the group used for window containers in the demo; the UI context itself does not infer a component group from a style ID. See [views.cpp](../src/demo/views.cpp) for a complete setup.

### Button icon colors

Button styles accept `iconColors`, an object with optional `normal`, `hover`,
`pressed`, `focused`, and `disabled` RGBA arrays. Each defaults to white. In C++,
set the optional `Style::iconColors` to `ButtonIconColors`. These colors multiply the button icon artwork; use white
SVG artwork for arbitrary colors. This works with `type: "none"` and leaves the
background and caption unchanged. Priority is disabled, pressed, hover, focused,
normal. Explicit icon colors override automatic disabled grayscale; styles without
`iconColors` retain their existing behavior. Icons keep their usual sampling.

```json
{"type":"none","iconColors":{"hover":[1,0.78,0.2,1],"pressed":[0.5,0.5,0.5,1]}}
```

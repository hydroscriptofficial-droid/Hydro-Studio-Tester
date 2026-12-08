# Hydro Draw — Official Package 0.1.0

Hydro Draw is the native 2D graphics package for Hydro Studio. It draws RGB/Hex color blocks and shapes on a logical canvas, then sends complete frames to the Studio renderer. The program itself does not sleep to pace animation; Studio plays the captured frames using the requested FPS after Runtime execution returns.

## Basic program

```hydro
import pkg official "draw"

window("Welcome to Hydro")
canvas(960, 540, 60)
background("#080D1C")
color("#00D9FF")
rect(100, 120, 600, 300)
circle(480, 270, 80, "#6C63FF")
line(80, 460, 880, 460, "#FFFFFF", 3)
text(180, 220, "Welcome to Hydro", "#FFFFFF", 48)
present()
```

## API

- `window(title)` or `window(title, width, height)` — set preview title; optional dimensions initialize the canvas at 60 FPS.
- `canvas(width, height, fps)` — configure logical pixel dimensions and frame rate. FPS range: 1–120.
- `background(color)` — set the frame background.
- `color(color)` — set the current fill/stroke color.
- `rect(x, y, width, height[, color])`, `rectangle(...)`, `block(...)` — filled rectangle aliases.
- `circle(centerX, centerY, radius[, color])` — filled circle.
- `line(x1, y1, x2, y2[, color[, thickness]])` — line segment.
- `pixel(x, y[, color])` — one logical pixel.
- `text(x, y, value[, color[, size]])` — text at the given top-left position; size 1–512.
- `present()` — submit the current frame and return its frame number.
- `fps()` / `fps(value)` — read or change the current FPS.
- `draw_frames()`, `draw_width()`, `draw_height()`, `draw_stop()` — frame/canvas information and stop control.

Colors accept common names, Thai color names, `#RGB`, `#RRGGBB`, and `#RRGGBBAA`. Coordinates use a top-left origin; x increases to the right and y increases downward.

The legacy `canvas_*` family remains available. When `draw` is imported, those operations are routed to the Studio canvas; without the package import, the original terminal canvas behavior is retained.

## Resource limits

Canvas dimensions are limited to 8,192 per side and 16,777,216 logical pixels total. An animation is limited to 10,000 frames and 100,000 drawing commands per run. A frame is limited to 50,000 shapes. These limits prevent accidental runaway output on mobile devices.

## Playback note

The first renderer release receives frame records after the Runtime process finishes and then plays them in Studio. This provides FPS-paced playback without adding frame delays to the Hydro Runtime. Live, frame-by-frame streaming during execution is a later enhancement.

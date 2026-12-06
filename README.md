# opengl_overlay_test

An experiment in drawing a click-through, transparent full-screen overlay window with OpenGL and GLFW.

## What it does

- Creates a borderless, transparent GLFW window sized to the monitor's native resolution.
- Draws a full-screen dimming layer with an adjustable alpha, plus an image "bubble" in the bottom-right corner that fades with UI inactivity. Rendering uses OpenGL 3.3 core shaders.
- The bubble can be dragged with the mouse. Everything else is click-through.
- Window styling uses Win32 calls (`WS_EX_LAYERED`, `WS_EX_TRANSPARENT`, topmost). The source also includes X11 and macOS includes, but the click-through code is Windows-specific.

## Tech stack

C++, OpenGL 3.3 core, GLFW, glad, stb_image. Visual Studio project.

## Build

Open `ConsoleApplication5.sln` in Visual Studio. You need GLFW, glad, and `stb_image.h` available to the project, and an image file for the bubble texture.

## Status

Proof of concept with a placeholder project name. Not polished, no tests.

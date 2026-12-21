#pragma once

// The rectangle of the window that shows the 3D view, in pixels.
struct Viewport {
    int x = 0;
    int y = 0;
    int width = 1;
    int height = 1;

    bool Contains(int px, int py) const {
        return px >= x && px < x + width && py >= y && py < y + height;
    }
};

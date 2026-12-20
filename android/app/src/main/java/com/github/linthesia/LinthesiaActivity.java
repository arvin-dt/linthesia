// Linthesia
// See COPYING for license information

package com.github.linthesia;

import org.libsdl.app.SDLActivity;

// SDL's activity, which runs main() of libmain.so: the game. SDL_image and
// SDL_ttf are inside it, only SDL itself is a library of its own.
public class LinthesiaActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "main" };
    }
}

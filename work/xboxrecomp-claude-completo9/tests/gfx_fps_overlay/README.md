# gfx_fps_overlay

Checks the optional frame counter that `src/kernel/nv2a_gpu_tt_shims.c` draws
through `xbox_BannerRender` (the D3D11 presenter calls it once per shown frame):

- `RECOMP_SHOW_FPS` unset, `0` or junk: nothing is drawn.
- `1`: after half a second a small bitmap in the top left corner, white text
  on a translucent black box (colours not premultiplied), redrawn twice a second.
- `2`: top right corner; the text grows with the screen height.

It includes the source file directly and needs no game files or GPU.

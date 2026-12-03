# First steps, 4: motion without flicker

The fourth of the five programs of [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md#step-4-motion-without-flicker):
a ball that flies over the screen and bounces off its edges; a tap throws
it toward the finger.

![The ball in the window on the computer](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-4.png)

Each frame is drawn in memory, in a small virtual screen around the ball,
and goes to the display in one piece, so the display never shows the ball
half drawn. `sdkconfig.defaults` turns virtual screens on,
`CONFIG_DGX_ENABLE_VSCREEN`.

In a terminal of ESP-IDF 6:

```sh
compote project create-from-example -p motion jef-sure/dgx:first_steps_4_motion
cd motion
idf.py build && build/host_cyd_s028r/first_steps_4_motion.elf    # in a window on the computer, Linux or macOS
idf.py --preset cyd_s028r build flash monitor  # on the CYD, on USB
```

On Windows only the second, or both in Linux under WSL2. Another board:
`python3 managed_components/jef-sure__boards/tools/board_select.py <board> .`,
then `idf.py --preset <board> build flash monitor`.

Make it yours: in `main/main.c`, change `RADIUS`, `SPEED`, `BOUNCE` and the
colors of the paper and of the ball.

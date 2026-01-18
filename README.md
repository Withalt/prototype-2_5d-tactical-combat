# BeltProto

5-minute prototype for a 2.5D belt-scroller tactical shooter with depth-based aiming and ally dodge command.

## Build (CMake + SFML 2.6)
```bash
cmake -S . -B build
cmake --build build --config Release
```

If SFML is installed via vcpkg, make sure your toolchain is set when configuring.

## Controls
- Move: WASD or Arrow keys
- Dash: Shift (2s cooldown, 0.2s boost)
- Aim: hover enemy hitboxes (HEAD/BODY/LEGS)
- LMB: hold to aim, release to fire when line is clear
- Hold LMB ~0.75s when blocked to order ally dodge; releasing while blocked will shoot your ally
- Reload: R
- Retry: Enter on game over

## Notes
- Prototype focuses on aim-by-part, ally blocking, and dodge-command timing.
- No cover system, pickups, or advanced AI in this pass.

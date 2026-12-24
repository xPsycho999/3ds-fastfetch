fastfetch-style system info tool for the 3DS.

- Build: `make` (devkitARM, libctru). There are no automated tests.
- Only show values actually read from the console. If a read fails, leave the row out instead of showing a placeholder.
- Keep double buffering off: the libctru console doesn't follow buffer swaps, so the text would flicker.
- The top screen fits 50 text columns, the bottom screen 40.
- Emulators return only some values, so check hardware fields on a real 3DS.

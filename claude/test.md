# Testing NetScorch

NetScorch is tested in Basilisk68k (`nerdistmonk/basilisk68k`), using the
`Q650.rom` ROM and a System 7.6 disk with Open Transport (`system7.img`, a
512 MB HFS volume named "untitled"). The ROM and disk are user uploads and
aren't in any repo. Prefs file:

```
rom /path/Q650.rom
disk /path/system7.img
ramsize 67108864
modelid 30
cpu 4
fpu true
screen win/640/480
nogui true
nocdrom true
nosound true
ignoresegv true
jit false
ether slirp
```

## Build

    PATH=<retro68>/bin:$PATH
    cmake -DCMAKE_TOOLCHAIN_FILE=<retro68>/m68k-apple-macos/cmake/retro68.toolchain.cmake -B build .
    make -C build -j$(nproc)

Netscape's own code builds with `-w`. Our code in `cmd/macfe68k` must have
no warnings under `-Wall -Wextra`. To check it:

1. Run `make VERBOSE=1` and save the output.
2. For each `cmd/macfe68k/*.c`, take its compile line, swap `-w` for
   `-Wall -Wextra` and `-o x.obj` for `-o /dev/null`, and run it.
3. Ignore warnings from Netscape headers; ours must be zero.

## Run

1. With the emulator **stopped**, install the app:
   `hmount system7.img; hdel :NetScorch; hcopy -m build/NetScorch.bin :NetScorch; humount`.
2. Start the test web server, `python3 -m http.server 8000 -d claude/testpages`.
   The guest reaches it as `http://10.0.2.2:8000/`, which is NetScorch's
   start page.
3. Start `Xvfb :99 -screen 0 1280x1024x24`, then boot the emulator with
   `DISPLAY=:99 basilisk68k --config prefs`. Booting takes about 3.5 minutes.
4. The Mac screen is the 640x480 area at +320+272 on the X display:
   `import -window root -crop 640x480+320+272 s.png`.
5. Double-click the NetScorch icon in the Finder; it takes about 2 minutes to
   load. The first xdotool click after boot is often lost, so make a
   throwaway click first. Command-key shortcuts are sent with `xdotool key alt+<key>`.
6. Quit with Command-Q, then shut down with Special > Shut Down
   (`claude/cputest/mac_shutdown.sh` in the basilisk68k repo). Wait for the
   emulator process to exit before stopping Xvfb. **Never kill the emulator**:
   that is a power cut for the guest and corrupts the disk image.

## Test pages

- `index.html`: text styles, list, rule, table with colours, JPEG and
  transparent GIF, and links.
- `long.html`: a long page, for scrolling.
- `form.html`: every form control.
- `http://10.0.2.2:1/`: port 1 is blocked by netlib, so it should show the
  "access to the port number given has been disabled" alert.

## Debugging

- **Trace file:** in a debug build, append lines to `trace.txt` with
  `fopen`/`fputs`/`fflush`. The file survives a crash. After a clean shut
  down, read it with `hcopy -t :trace.txt`.
- **Crashes (bomb box):** start the emulator with `--gdb-port 1234` (this
  turns off the JIT, so the Mac runs slower) and connect with
  `gdb-multiarch`, typing `set endian big` before `target remote localhost:1234`.
  1. After boot, press Ctrl-C and read the `SysError` address from the trap
     table: `x/wx 0x1524`.
  2. Set `break *<addr> if ($d0 & 0xffff) == <error number>` and continue.
  3. When it stops, walk the `a6` frame chain (saved `fp` at `fp`, return
     address at `fp+4`).
  4. To turn those addresses into function names: find the code base by
     searching for bytes from a return address in `build/NetScorch.code.bin.gdb`,
     subtract the base, and run `m68k-apple-macos-addr2line -f -e build/NetScorch.code.bin.gdb`.
- **Error type 12 with trap `ABFF`** is `DebugStr`. It comes from a failed
  `XP_ASSERT`: with no debugger installed, System 7 turns it into error 12.
- **An app that quits silently** has usually failed a C `assert`, which ends
  in `exit`.

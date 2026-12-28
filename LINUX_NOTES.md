# Compilation notes

## Required tools
C13 requires 4 major external dependencies in order to compile.

- Rust (e.g. Arch [rust](https://archlinux.org/packages/?name=rust))
- GCC (e.g. Arch [gcc](https://archlinux.org/packages/?name=gcc))
- Qt6 development libraries (e.g. Arch [qt6-base](https://archlinux.org/packages/?name=qt6-base))
- CMake (e.g. Arch [cmake](https://archlinux.org/packages/?name=cmake))

Run `build_linux_native_debug_dyn.sh` to build C13.

If the build script ran successfully, it will drop the final binary at `./target/Linux-GCC-Native-Debug-Dyn/install/bin/c13`.

## Launching the program
Invoke the binary with no arguments in order to launch the main program. On first launch, a callsign will be randomly picked and the client will connect to the main Dixonary server.

`./target/Linux-GCC-Native-Debug-Dyn/install/bin/c13`

The program writes to one of two well-known locations on the filesystem.

If a directory called `c13-portable-data/` exists in the same directory as the executable, C13 will write its logs and database in `c13-portable-data/`.

Otherwise, C13 will write its files in `$XDG_DATA_HOME/c13-dscr-client/`.

## Importing a dictionary
This command will merge any differences from the imported file into C13's database.

Note that additional options saved by other clients will be silently dropped.

`./target/Linux-GCC-Native-Debug-Dyn/install/bin/c13 --dictionary-import rust/crates/fe56_translation/tests/artifacts/DICTIONARY-1.save --quit`

## Exporting a dictionary
This command will export the dictionary stored in C13's database to a JSON file compatible with the base game and other clients.

Note that this command will completely overwrite the contents of the destination file.

`./target/Linux-GCC-Native-Debug-Dyn/install/bin/c13 --dictionary-export new-DICTIONARY-1.save --quit`

## Setting a callsign
The GUI currently has no functional way of setting a callsign. This argument will do so.

`./target/Linux-GCC-Native-Debug-Dyn/install/bin/c13 --set-callsign 6432 --quit`

## Setting a relay URL
The GUI currently has no functional way of setting the relay URL. This argument will do so.

Note that the URL string will be saved into the database even if malformed, so in order to recover from a bad URL input, a good one must be given to replace the bad input.

`./target/Linux-GCC-Native-Debug-Dyn/install/bin/c13 --set-url wss://dscr-relay.dixonary.co.uk --quit`

## Known issues
- The bottom left connection pill and the connection dialog do nothing.
- The ARCHIVE and DELETE buttons on the dictionary editor do nothing.
- The only way that default spacing settings can be customized is by importing a dictionary or directly editing the sqlite database.
- To transmit a message, type Ctrl + Enter. The SEND button in the message editor does nothing.
- The |-53 viewer does not have camera controls.
- The |-577 player pops and distorts.

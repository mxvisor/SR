# SR

The static recompiler (for DOS and Windows executables) itself.

This utility takes an original DOS (LE) or Windows (PE) executable and information about the original executable as an input and produces llasm version of the executable (*.llasm* and *.llinc* files).

The generated assembler version requires additional files to compile and run. The non-specific files are in the *llasm-support* subdirectory.

The utility uses files from [udis86](http://udis86.sourceforge.net/ "Udis86 Disassembler Library for x86 / x86-64") library (version 1.7.2) -- the source is in the *udis86-1.7.2* subdirectory.

The utility can be built using [scons](http://scons.org/ "SCons: A software construction tool") -- the result is two executable files: *SR.exe* for DOS executables and *SRW.exe* for Windows executables. The code shared by both is in the *core* subdirectory, the loaders of the two formats are in *frontends/le* and *frontends/pe*.

The utility uses c++ containers by default or optionally [Judy](http://judy.sourceforge.net/ "Judy Arrays Web Page") library.

If you're not using prebuilt Judy library, but you're compiling it yourself, then you might try using [this fork](https://github.com/dlmiles/libjudy "Fork of the Judy C library") which contains some patches and bugfixes.

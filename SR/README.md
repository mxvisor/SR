# SR

The static recompiler (for DOS and Windows executables) itself.

This utility takes an original DOS (LE) or Windows (PE) executable and information about the original executable as an input and produces llasm version of the executable (*.llasm* and *.llinc* files).

The generated assembler version requires additional files to compile and run. The non-specific files are in the *llasm-support* subdirectory.

The utility uses files from [udis86](http://udis86.sourceforge.net/ "Udis86 Disassembler Library for x86 / x86-64") library (version 1.7.2) -- the source is in the *udis86-1.7.2* subdirectory. It is changed in two places: *movzx*/*movsx* with a 16-bit source and no 32-bit operand size have a 16-bit destination (*itab.c*, *optable.xml*), and each operand tells where its field (displacement, immediate, far pointer) lies in the instruction (*_raw_ofs*, *_raw_len*), by which SR finds the operand of a fixup. SR calls udis86 only from *core/SR_disasm.c*; the rest of the code reads the decoded instruction (*ud_t*).

The utility can be built using [scons](http://scons.org/ "SCons: A software construction tool") -- the result is an executable file *SR.exe*. It reads both formats and tells them by the signature of the file. The code shared by both is in the *core* subdirectory, the loaders of the two formats are in *frontends/le* and *frontends/pe*. A third loader, *frontends/mz*, reads a real-mode DOS program (an MZ executable with 16-bit code and no extender): its image is loaded and relocated at a fixed segment (`real_mode_load_segment` of SR.cfg), and its code is translated with the segment registers of the runtime (*core/SR_real16.c*, *core/SR_full_llasm_real16.inc*). A fourth, *frontends/ne*, reads a 16-bit protected-mode DOS program (an NE of an extender such as Borland's RTM), with its segments from `ne_load_base` on.

The utility uses c++ containers by default or optionally [Judy](http://judy.sourceforge.net/ "Judy Arrays Web Page") library.

If you're not using prebuilt Judy library, but you're compiling it yourself, then you might try using [this fork](https://github.com/dlmiles/libjudy "Fork of the Judy C library") which contains some patches and bugfixes.

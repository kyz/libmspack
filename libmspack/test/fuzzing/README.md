# Fuzzing libmspack

libFuzzer harnesses for the decompressors. They also build with AFL++ and
are laid out so that [OSS-Fuzz](https://google.github.io/oss-fuzz/) could
use them, although libmspack is not part of OSS-Fuzz today (see
https://github.com/kyz/libmspack/pull/44 and
https://github.com/google/oss-fuzz/pull/5085).

## The fuzzers

| Fuzzer | What it calls |
|---|---|
| `fuzz_cabd` | CAB `open()` or `search()`, then `extract()` for every file. Options: salvage mode, MSZIP repair, buffer sizes, a second pass in reverse order. |
| `fuzz_cabd_multi` | Splits the input into up to three cabinets, opens each, joins them with a fuzzer-chosen sequence of `append()` and `prepend()`, then extracts from every resulting set. |
| `fuzz_chmd` | CHM `open()` or `fast_open()`, `fast_find()` for a fuzzer-supplied name and for names known to exist, then `extract()`, optionally a second time in reverse order. |
| `fuzz_szddd` | SZDD `open()` + `extract()`, and `decompress()`. |
| `fuzz_kwajd` | KWAJ `open()` + `extract()`, and `decompress()`. |
| `fuzz_oabd` | OAB `decompress()` and `decompress_incremental()` (patch plus base file). |
| `fuzz_lzxd` | `lzxd_init()` with any window size, reset interval and buffer size, LZX DELTA with reference data, `lzxd_set_output_length()`, repeated `lzxd_decompress()` calls of different sizes. |
| `fuzz_qtmd` | The same for the Quantum decoder. |
| `fuzz_mszipd` | The same for MSZIP, in CAB and KWAJ form, with and without repair mode. |
| `fuzz_lzssd` | `lzss_decompress()` in its three modes. |

## Building and running

    ./build.sh asan
    python3 mkcorpus.py ../../.. corpus
    ./out/asan/fuzz_cabd -dict=mspack.dict corpus/cabd

`build.sh` compiles `mspack/*.c` directly, so it needs clang but not
autotools. `mkcorpus.py` turns the files in `test/test_files` and
`cabextract/test/cabs` into seeds, and carves raw LZX, Quantum and MSZIP
streams out of the cabinets for the three decoder fuzzers. There are no
real SZDD or OAB files in the tree, so those two get a few handmade seeds.

The library is built with `FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION`
defined, which makes `cabd.c` and `oabd.c` carry on after a bad CAB block
checksum or OAB block CRC. A fuzzer cannot guess a checksum, so without
this it would rarely get past the first data block.

## Input format

All fuzzers use the `mspack_system` in `fuzz_system.h`. It does no file
I/O: files opened for reading are parts of the fuzz input, and files opened
for writing are thrown away, after every byte has been read back so that
sanitizers check it.

The first 12 bytes of every input are a control block, not file data:

| Bytes | Meaning |
|---|---|
| 0 | flags: 0x01 short reads, 0x02 short writes, 0x80 a fault repeats on every later call, 0x04..0x40 fuzzer-specific |
| 1-3 | fuzzer-specific options (window bits, buffer sizes, ...) |
| 4-5 | fail the Nth `read()`, little-endian, 0 = never |
| 6-7 | fail the Nth `alloc()` |
| 8-9 | fail the Nth `write()` |
| 10 | fail the Nth `seek()` |
| 11 | fail the Nth `open()` |

Twelve zero bytes mean no faults and default options. To turn a crashing
input back into a plain file, drop the control block: `tail -c +13 input`.

Fuzzers that need more than one file (`fuzz_cabd_multi`, `fuzz_chmd`,
`fuzz_oabd`, `fuzz_lzxd`) split the rest of the input on the four bytes
`F5 53 45 50`.

The system also aborts if the library leaves a file open at the end of a
run, or calls `open()` or `alloc()` with a system pointer other than the
one it was given.

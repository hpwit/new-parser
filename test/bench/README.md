# Benchmark kernels

21 short programs in `kernels/`, each testing one thing (byte arrays, 2D arrays, recursion, floats, `switch`, hashing, text...). A kernel is a script that is also valid C++, so the script and GCC run the same source and must emit the same values.

- `./run.py`: on QEMU's esp32s3, the instructions executed by the script and by the C++ (`-O2`, `-Os`), and the bytes of code. The counts are exact and repeat from run to run, so any change of the generated code shows. They are not cycles.
- `./run.py --check` compares with `baseline.json`, `--update` rewrites it.
- `./run.py --sketch` rewrites `../board_s3/BenchKernels/kernels.h`. That sketch gives the real times on a board.

`KNOWN` in `run.py` lists the kernels the compiler gets wrong today, with the cause.

To write a kernel: globals and functions as in C++, a `void main()`, results through `emit(int)`, `external float root(float x);` for the square root. No `^`, no `++` inside an expression, parentheses around every `&`, `|` and shift. Bring floats to a coarse integer before `emit()`.

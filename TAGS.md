# Source tags

Tags mark compiler workarounds, bugs in the original game and assembly. Put the tag above the code it explains. Use `//` in C and C++ and `;` in assembly.

## Hacks

Use `@hack` when a simpler version changes the compiler’s output. Explain what has to stay and show the alternative. One note can cover a loop or a group of related expressions.

In [`box_nearest.cpp`](src/collision/box_nearest.cpp), the three references look interchangeable with direct member access.

```cpp
// @hack spelling: keep the coordinate references here. the direct form
// reads point->x, point->y and point->z at each use
const float &x = point->x;
const float &y = point->y;
const float &z = point->z;
```

Try replacing `x`, `y` and `z` with `point->x`, `point->y` and `point->z` at each use. Remove the three declarations and [build with the game](README.md#build).

```sh
make && grep ' box_nearest at ' build/verify.txt
```

If `make` succeeds, keep the simpler code and remove the tag. Otherwise restore the references.

| Kind | When to use it |
|---|---|
| `implicit` | The code depends on unspecified or undefined behavior, such as evaluation order or a missing return. |
| `type` | A type misrepresents the object, such as a vector declared as bytes. |
| `redundant` | A store, test, local or barrier has no effect on the result. |
| `spelling` | The order of operations, a repeated helper body or another unusual expression matters. |
| `link` | A change affects a different function. Name the dependency, as in [`mesh_queue.h`](src/render/mesh_queue.h). |

Use `link` for a dependency across functions. Otherwise use the first applicable kind. Ordinary choices such as `while` versus `for` need no tag. Leave experiment logs and register assignments out of the source.

## Bugs

Use `@bug` at the cause of a defect preserved from the original. State the condition that triggers it and the consequence you can establish.

At 30 fps the game takes two steps per frame. Only the second queues draws. The comment in [`draw_task.cpp`](src/render/draw_task.cpp) explains how that affects the next check for space.

```cpp
// @bug logic: only the last step queues draws. at 30 fps the first step
// saves zero counts here, so effects on the second step always see
// empty pools
```

| Kind | Failure |
|---|---|
| `memory` | An invalid read, write or free, or a leak. Give the cause, such as an index past the end. |
| `uninitialized` | A local, field, output or return value is read before it’s set. |
| `logic` | A wrong operand or unit, an impossible test, or a missing, repeated or mistimed update. |
| `arithmetic` | Overflow, an excessive shift, division by zero or an out-of-range conversion. |
| `mismatched-call` | Arguments, return type or calling convention disagree with the callee. Say what it expects. |

An unused field alone isn’t a bug. If the code reads past an array, describe that access. Only mention a crash if you can show it happens.

## Assembly

Use `@asm` for each assembly function or inline assembly block. One tag can cover a sequence of [macro expansions](sdk/sofdec/mpv/idct.c). A [label with no instructions](sdk/xapi/rtl_heap.c) needs no tag.

Choose the first kind supported by the evidence.

| Kind | Evidence |
|---|---|
| `opcode` | The target compiler cannot emit this instruction from C, C++ or an intrinsic. |
| `operand` | The compiler can emit the instruction but wouldn’t choose this operand. If the evidence is in a caller, name it. |
| `abi` | Stack, segment or return behavior falls outside the calling convention. |
| `name` | A known library source contains the assembly. Name the file. |
| `open` | The origin is uncertain. Say what’s missing. |

Try an intrinsic first. Packed SSE, `sfence`, `xchg` and a `lock` prefix alone don’t establish handwritten assembly. For example, [`_unwind_handler`](sdk/libcmt/seh/exsup.asm) uses instructions the compiler could have generated. Its origin remains open.

Wrap inline assembly in `// clang-format off` and `// clang-format on` to keep each instruction on its own line.

## What lint checks

`make lint` checks the tag, kind, colon and description. It also rejects register names in `@hack` comments. Reviewers check the claim against the source and the [build report](TOOLCHAIN.md#reading-a-report).

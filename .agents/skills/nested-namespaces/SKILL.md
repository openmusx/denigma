---
name: nested-namespaces
description: Denigma C++ namespace style, including names in anonymous namespaces. Use when adding, editing, reviewing, or refactoring C++ namespace declarations, or any file-local name, in this repository.
---

# Nested namespaces

Use nested namespace blocks, never C++17 concatenated namespace declarations.

```cpp
namespace denigma {
namespace classify {

// Declarations and definitions.

} // namespace classify
} // namespace denigma
```

Do not write `namespace denigma::classify {`.

## Names in anonymous namespaces

A unity build compiles several `.cpp` files of a target as one translation unit, so the anonymous
namespaces of those files become one namespace. Two files that each define a file-local `lookup`,
`kFirstCode`, or `Entry` then collide. Give every name you add to an anonymous namespace, and every
file-local `static`, a qualifier that identifies what the file is about.

```cpp
namespace {

constexpr char32_t kSymbolFontFirstCode = 0x20;           // not kFirstCode
using SymbolFontTable = std::array<char16_t, 224>;          // not Table
const SymbolFontTable* symbolFontTableFor(const FontInfo&); // not tableFor
struct ChordSuffixElementText { /* ... */ };                // not ElementText

} // namespace
```

Choose the qualifier from the file's subject, such as `symbolFont`, `chordSuffix`, or `gapReport`. A name that already says something only this file means, such as `SymbolFontFacts`,
needs nothing more. Apply this to new code; rename an existing unqualified name only when you are
already changing it.

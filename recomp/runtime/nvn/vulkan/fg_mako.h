// MAKO FG's package, checked (plan docs/superpowers/plans/2026-12-16-ps5-framegen.md, task 9). MAKO FG's weights and
// shaders are CC BY-NC 4.0 and its runtime is closed: nothing of it is in this repository or the title; the player
// may put a package in /app0/framegen/mako. Its pass order and bindings are not published, so the facade only says
// whether the package is whole - no pass of it ever runs (fg_ext.cpp).
//
// A package: MANIFEST.json, {"version": "1.30", "files": {"model/weights.bin": {"sha256": "<64 hex>", "size": N},
// ...}} (or "files" as an array of {"path", "sha256", "size"}), with the four files model/weights.bin, model/ops.spv,
// model/transport.spv and model/mixture.spv listed and present: each of its exact size, at most 64 MiB, with that
// SHA-256 (mbedTLS); every path relative and inside the package; each .spv starting with SPIR-V's magic number.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char version[32];
    uint64_t sizes[4];  // the four files', in the order above
    bool ok;
    char why[192];      // what is wrong: the file and the problem
} MakoPackage;

#define MAKO_MAX_FILE (64ull << 20)

// root: the package's directory. False: out->why says why (no MANIFEST.json: "not found").
bool mako_validate(const char *root, MakoPackage *out);

#ifdef __cplusplus
}
#endif

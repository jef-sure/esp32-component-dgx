/*
 * build_all.c
 *
 *  What a build that does not compile scripts gives the interpreter: every
 *  core command, the fields of an owner, the classes and the objects, the
 *  classes below classes in C and the methods C calls, for modules from
 *  anywhere, and no set of commands in C added by dgx_tcl_init(), so the
 *  program adds its sets itself. A build that compiles scripts gives a
 *  table of its own in place of this file, see dgx_tcl_build.h.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_tcl_build.h"

#define DGXT_CORE_ENTRY(core, name, usage, min, max, flags, function) [DGXT_CORE_##core] = function,
const dgxt_core_fn_t dgxt_core_fns[DGXT_CORE_COUNT] = {DGXT_CORES(DGXT_CORE_ENTRY, DGXT_CORE_NONE)};

const dgxt_build_t dgxt_build = {NULL, 0, &dgxt_owner_ops, &dgxt_class_ops, &dgxt_object_ops, &dgxt_cbase_ops, &dgxt_call_ops};

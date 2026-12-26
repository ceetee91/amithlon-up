/* SPDX-License-Identifier: MIT */
/* RunPPC's stack arguments: PP_StackSize bytes from PP_Stack, at 24(r1)
 * as WarpOS puts them. Returns the first plus twice the second. */
    .text
    .globl stack_arguments
    .type stack_arguments,@function
stack_arguments:
    lwz 3,24(1)
    lwz 4,28(1)
    add 3,3,4
    add 3,3,4
    blr

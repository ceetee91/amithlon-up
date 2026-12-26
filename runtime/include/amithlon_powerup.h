/* SPDX-License-Identifier: MIT */
/* The PowerUp kernel's functions that PPC code of ppc.library calls by
 * name (the ELF loader resolves them): ppc.library's 68k loader and
 * amithlon-ppc share this list. Function i is native call
 * AMITHLON_POWERUP_NATIVE + i; its arguments follow the SysV ABI (r3-r10,
 * f1-f8, then 8(r1)), its result is r3 (r3:r4 for 64 bits).
 *
 * The names are those of EGCS-WarpUP's powerup_protos.h, as collected in
 * work/docs/PPC_API_RESEARCH.md. Only append: the numbers are the
 * interface. */
#ifndef AMITHLON_POWERUP_H
#define AMITHLON_POWERUP_H

#define AMITHLON_POWERUP_NATIVE 0x1000
/* An import the list does not have: logged, returns 0. */
#define AMITHLON_POWERUP_UNKNOWN 0x1fff

#define AMITHLON_POWERUP_FUNCTIONS(F) \
    F(PPCAllocMem) F(PPCFreeMem) F(PPCAllocVec) F(PPCFreeVec) F(PPCCreatePool) F(PPCDeletePool) \
    F(PPCAllocPooled) F(PPCFreePooled) F(PPCAllocVecPooled) F(PPCFreeVecPooled) \
    F(PPCOutput) F(PPCInput) F(PPCOpen) F(PPCClose) F(PPCRead) F(PPCWrite) F(PPCSeek) \
    F(PPCCallOS) F(PPCCallM68k) \
    F(PPCSignal) F(PPCWait) F(PPCFindTask) F(PPCAllocSignal) F(PPCFreeSignal) F(PPCSetSignal) \
    F(PPCCreateTask) F(PPCDeleteTask) F(PPCGetTaskAttr) F(PPCSetTaskAttr) F(PPCFinishTask) F(PPCGetAttr) \
    F(PPCVersion) F(PPCRevision) \
    F(PPCCacheFlush) F(PPCCacheFlushAll) F(PPCCacheInvalid) F(PPCCacheClearE) F(PPCCacheInvalidE) \
    F(PPCCacheTrashE) \
    F(PPCCreatePort) F(PPCDeletePort) F(PPCObtainPort) F(PPCReleasePort) F(PPCCreateMessage) \
    F(PPCDeleteMessage) F(PPCGetMessage) F(PPCGetMessageAttr) F(PPCReplyMessage) F(PPCSendMessage) \
    F(PPCWaitPort) F(PPCCreatePortList) F(PPCDeletePortList) F(PPCAddPortList) F(PPCRemPortList) \
    F(PPCWaitPortList) F(PPCGetPortListAttr) F(PPCSetPortListAttr) \
    F(PPCInsert) F(PPCAddHead) F(PPCAddTail) F(PPCRemove) F(PPCRemHead) F(PPCRemTail) F(PPCEnqueue) \
    F(PPCFindName) F(PPCNewList) F(PPCInsertSync) F(PPCAddHeadSync) F(PPCAddTailSync) F(PPCRemoveSync) \
    F(PPCRemHeadSync) F(PPCRemTailSync) F(PPCEnqueueSync) F(PPCFindNameSync) \
    F(PPCNextTagItem) F(PPCFindTagItem) F(PPCGetTagData) \
    F(PPCObtainSemaphore) F(PPCReleaseSemaphore) F(PPCAttemptSemaphore) F(PPCObtainSemaphoreShared) \
    F(PPCAttemptSemaphoreShared) F(PPCCreateSemaphore) F(PPCDeleteSemaphore) \
    F(PPCObtainSemaphoreByName) F(PPCAttemptSemaphoreByName) \
    F(PPCRawDoFmt) F(PPCprintf) F(PPCsprintf) F(PPCfprintf) F(PPCkprintf) F(PPCvprintf) F(PPCvsprintf) \
    F(PPCvfprintf) F(PPCvkprintf) \
    F(PPCReadByte) F(PPCReadWord) F(PPCReadLong) F(PPCWriteByte) F(PPCWriteWord) F(PPCWriteLong) \
    F(PPCCoerceMethodA) F(PPCDoMethodA) F(PPCDoSuperMethodA) \
    F(PPCCreateTimerObject) F(PPCDeleteTimerObject) F(PPCSetTimerObject) F(PPCGetTimerObject) \
    F(PPCAdd64) F(PPCSub64) F(PPCNeg64) F(PPCCmp64) F(PPCMulu64) F(PPCMuls64) F(PPCDivu64) F(PPCDivs64) \
    F(PPCModu64) F(PPCMods64) F(PPCDivRem64) F(PPCAnd64) F(PPCOr64) F(PPCXor64) F(PPCLsl64) F(PPCLsr64) \
    F(PPCAsl64) F(PPCAsr64) \
    F(PPCLoadObject) F(PPCUnLoadObject) F(PPCLoadObjectTagList) F(PPCOpenLibrary) F(PPCCloseLibrary) \
    F(PPCGetLibSymbol) F(PPCGetObjectAttrs) \
    F(strcmp) F(strcpy) F(strlen)

#define AMITHLON_POWERUP_ENUM(name) POWERUP_##name,
enum amithlon_powerup_function { AMITHLON_POWERUP_FUNCTIONS(AMITHLON_POWERUP_ENUM) POWERUP_COUNT };
#undef AMITHLON_POWERUP_ENUM

#endif

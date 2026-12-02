#ifndef AOE2DC_ELF_GLOBALS_H
#define AOE2DC_ELF_GLOBALS_H

/* Copies the initial values of the original data globals used by the
 * decompiled code from the user's AGE2.ELF (SLES-50282). Must run before
 * any of that code; returns 0 on success, -1 if the ELF cannot be read. */
int elf_globals_load(const char *elf_path);

#endif

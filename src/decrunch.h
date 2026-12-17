/* Amiga cruncher formats, as WHDLoad's resload_Decrunch knows them:
 * RNC1 (old and new), RNC2, Imploder (IMP!, ATN!), TPWM, Crunch-Mania
 * (CrM!, CrM2, Crm!, Crm2). */
#ifndef DECRUNCH_H
#define DECRUNCH_H

#include <stddef.h>
#include <stdint.h>

/* the format of packed data ("RNC1", "IMP!"...) or NULL */
const char *dc_format(const uint8_t *p, size_t n);
/* the unpacked size its header gives, 0 if it is not packed data */
uint32_t dc_rawsize(const uint8_t *p, size_t n);
/* how many bytes of p the packed data takes, as far as the header tells
 * (TPWM does not: n then); 0 if not packed */
size_t dc_packedsize(const uint8_t *p, size_t n);
/* unpack into a new buffer (*out, free() it): the unpacked size; 0 if p is
 * not packed data; -1 if it is damaged (*why says how) */
long dc_unpack(const uint8_t *p, size_t n, uint8_t **out, const char **why);

#endif

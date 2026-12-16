#ifndef LHA_H
#define LHA_H
#include <stdint.h>
#include <stddef.h>

typedef struct {
    char *name;                  /* path inside the archive, '/' separated */
    uint32_t off, packed, orig;  /* compressed data in the archive, sizes */
    char method[6];              /* "-lh5-" */
    int has_crc;                 /* level 0 headers may end before it */
    uint16_t crc;                /* CRC-16 of the original bytes */
} lha_entry_t;

/* the members of an archive in memory (directories left out); count, -1 never */
int lha_index(const uint8_t *arc, size_t len, lha_entry_t **out);
void lha_free_index(lha_entry_t *e, int n);
/* one member's bytes (malloc'd, e->orig long), NULL if it cannot be read
   or its CRC is wrong */
uint8_t *lha_extract(const uint8_t *arc, const lha_entry_t *e);

#endif

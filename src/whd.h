/* WHDLoad support: the Slave of an installed game or demo (see WHDLOAD.md).
 *
 * ami68x does not run the WHDLoad program: it reads the Slave itself, from
 * the structure documented in WHDLoad's autodoc ("WHDLoad.Slave/--Overview--")
 * and include file whdload.i. */
#ifndef AMI_WHD_H
#define AMI_WHD_H

#include <stdint.h>
#include <stddef.h>

#define WHD_MAX_VERSION 20      /* the newest Slave structure known (WHDLoad 20.x) */
#define WHD_MAX_KICKS   16
#define WHD_MAX_MEMCFG  32
#define WHD_MAX_WARN    16

/* ws_Flags */
#define WHDLF_Disk        (1u << 0)
#define WHDLF_NoError     (1u << 1)
#define WHDLF_EmulTrap    (1u << 2)
#define WHDLF_NoDivZero   (1u << 3)
#define WHDLF_Req68020    (1u << 4)
#define WHDLF_ReqAGA      (1u << 5)
#define WHDLF_NoKbd       (1u << 6)
#define WHDLF_EmulLineA   (1u << 7)
#define WHDLF_EmulTrapV   (1u << 8)
#define WHDLF_EmulChk     (1u << 9)
#define WHDLF_EmulPriv    (1u << 10)
#define WHDLF_EmulLineF   (1u << 11)
#define WHDLF_ClearMem    (1u << 12)
#define WHDLF_Examine     (1u << 13)
#define WHDLF_EmulDivZero (1u << 14)
#define WHDLF_EmulIllegal (1u << 15)

typedef struct {
    uint8_t  *code;         /* the Slave's only hunk: file data, then zeroes up to alloc_len */
    uint32_t  code_len;     /* bytes of code in the file */
    uint32_t  alloc_len;    /* the hunk's size from the hunk header */
    uint32_t  hdr_size;     /* bytes of the WHDLoadSlave structure for this ws_Version */

    uint16_t  version, flags;
    int       newer;        /* ws_Version > WHD_MAX_VERSION: read as a version 20 structure,
                               shown by --whdinfo, but it must not be started */
    uint32_t  basemem;
    uint16_t  gameloader;                   /* offset of the entry point */
    const char *currentdir, *dontcache;     /* NULL if not set */
    int       has_keys;                     /* ws_Version >= 4 */
    uint8_t   keydebug, keyexit;
    int       has_expmem;                   /* ws_Version >= 8 */
    int32_t   expmem;                       /* < 0: optional */
    const char *name, *copy, *info;         /* ws_Version >= 10 */
    uint32_t  kicksize;                     /* ws_Version >= 16 */
    uint16_t  kickcrc;                      /* 0xFFFF: a table of Kickstarts */
    int       nkick;
    struct { uint16_t crc; const char *name; } kick[WHD_MAX_KICKS];
    const char *config;                     /* ws_Version >= 17 */
    int       nmemcfg;                      /* ws_Version >= 20 */
    struct { uint32_t base; int32_t exp; } memcfg[WHD_MAX_MEMCFG];

    int       nwarn;                        /* problems that do not stop it */
    char      warn[WHD_MAX_WARN][200];
} whd_slave_t;

/* Reads and checks a Slave file held in memory. 0 = valid (s filled, free it
 * with whd_slave_free), -1 = not a valid Slave: err says why, in the host's
 * language. Nothing of the Slave is run. A Slave for a newer WHDLoad than
 * the structures known here is read as far as they go, with s->newer set:
 * whoever starts a Slave must refuse it then. */
int  whd_slave_parse(const uint8_t *file, size_t len, whd_slave_t *s, char *err, size_t errlen);
void whd_slave_free(whd_slave_t *s);

/* ami68x --whdinfo <file>: prints what the Slave says; exit code 0 if valid,
 * 5 if valid but for a newer WHDLoad, 10 if not a valid Slave, 20 if unreadable */
int  whd_info(const char *path);

const char *whd_rawkey_name(int code, char *buf, size_t n);

#endif

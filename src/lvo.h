#ifndef AMI_LVO_H
#define AMI_LVO_H

/* One jump-table slot: function name ("" = private/reserved) and its
 * arguments as "name/REG,name/REG". */
typedef struct { const char *name; const char *args; } lvo_fn_t;

typedef struct {
    const char *lib;
    int bias;            /* LVO of entry i is -(bias + 6*i) */
    int n;
    const lvo_fn_t *fns;
} lvo_lib_t;

extern const lvo_lib_t lvo_libs[];

#endif

/* image.h - NUON executable containers: retail "Bles" wrapper, MPE COFF,
 * homebrew NUONROM-DISK (NUON.CD), and ISO9660 disc images.
 *
 * Everything here was measured from disc images and the SDK's own tools
 * (coffdump, vmnm) run as black boxes. See docs/FORMATS.md.
 */
#ifndef NUON_IMAGE_H
#define NUON_IMAGE_H
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#ifndef _WIN32
#define _fseeki64 fseeko
#define _ftelli64 ftello
#endif

#define COFF_MAGIC_MPE   0x0120
#define BLES_MAGIC       "Bles"
#define NUON_MAX_SECTS   256

typedef struct {
    char     name[9];
    uint32_t paddr, vaddr, size, file_off, flags;
} coff_sect_t;

typedef struct {
    int         wrapped;        /* 1 if a Bles wrapper was stripped */
    uint32_t    wrap_size;      /* bytes of wrapper before the COFF */
    uint32_t    entry;
    uint16_t    flags;
    int         nsects;
    coff_sect_t sect[NUON_MAX_SECTS];
    const uint8_t *coff;        /* points into the caller's buffer */
    size_t      coff_size;
} nuon_image_t;

/* Parse a nuon.run / .cof buffer (Bles-wrapped or bare). 0 on success,
 * otherwise writes a one-line reason into err. */
int nuon_parse(const uint8_t *buf, size_t len, nuon_image_t *img, char *err, size_t errlen);

/* NUONROM-DISK (homebrew NUON.CD): find a file by name; 0 on success. */
int nuoncd_find(const uint8_t *buf, size_t len, const char *name, uint32_t *off, uint32_t *size);

/* ISO9660: locate a file by path ("NUON/NUON.RUN"), case-insensitive. */
int iso_find(FILE *f, const char *path, uint64_t *off, uint32_t *size);

#endif

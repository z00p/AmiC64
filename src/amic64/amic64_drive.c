/* AmiC64 - the True 1541's disk and its image file (24 Dec 2026)
 *
 * A VICE state has the 1541's whole disk in it, and after loading one VICE leaves the drive without its image
 * (drive->image = NULL): the game goes on reading and writing the disk in memory, and nothing it writes
 * reaches the file again. Here the drive gets its image back after a load.
 *
 * The state's disk and the file may not be the same: the game may have saved to the disk since. Whole tracks
 * go back to the file, so carrying on with the old disk would mix two versions of it.
 * - the same data: the state's disk stays in the drive, joined to the file again;
 * - different, and the state's writes were in the file when it was saved (the caller knows): the file is the
 *   newer one, and the drive reads it again, as the virtual drive always does;
 * - different, and they may not have been (a state from 1.2.1 or older): the state's disk stays, on its own.
 *
 * Only VICE's own calls here, so the PC build tests it (x64-app). */

#include "vice.h"

#include <string.h>

#include "attach.h"
#include "cbmdos.h"
#include "diskimage.h"
#include "drive.h"
#include "gcr.h"
#include "log.h"
#include "resources.h"
#include "types.h"

#include "amic64_drive.h"

static drive_t *drive8(void)
{
    int tde = 0;
    if (resources_get_int("Drive8TrueEmulation", &tde) < 0 || !tde || diskunit_context[0] == NULL) return NULL;
    return diskunit_context[0]->drives[0];
}

/* the current track, if the game changed it, into the image: VICE does that only as the head moves on.
 * Not in the middle of a write: the rest of the sector is still to come. */
int amic64_drive_writeback(void)
{
    drive_t *d = drive8();
    if (d == NULL || d->image == NULL) return 1;
    if (d->GCR_dirty_track && d->read_write_mode == 0) return 0;
    drive_gcr_data_writeback_all();
    return 1;
}

/* 1: what the drive writes goes to its image (or there is nothing to write to) */
int amic64_drive_joined(void)
{
    drive_t *d = drive8();
    return d == NULL || d->image != NULL || (!d->GCR_image_loaded && !d->P64_image_loaded);
}

/* skip: a half track (from 2) not looked at, 0 for none */
static int same_disk(const disk_image_t *image, const gcr_t *a, const gcr_t *b, unsigned int skip)
{
    unsigned int i, s, n;
    if (image->type == DISK_IMAGE_TYPE_G64) {
        for (i = 0; i < image->max_half_tracks && i < MAX_GCR_TRACKS; i++) {
            if (i + 2 == skip) continue;
            if (a->tracks[i].size != b->tracks[i].size) return 0;
            if (a->tracks[i].size && memcmp(a->tracks[i].data, b->tracks[i].data, (size_t)a->tracks[i].size)) return 0;
        }
        return 1;
    }
    /* .d64: the sectors, as the file has them (the gaps between them differ once a game has written) */
    for (i = 1; i <= image->tracks; i++) {
        const disk_track_t *ta = &a->tracks[i * 2 - 2], *tb = &b->tracks[i * 2 - 2];
        if (i * 2 == skip) continue;
        if (ta->data == NULL || tb->data == NULL) {
            if (ta->data != tb->data) return 0;
            continue;
        }
        /* most tracks were never written to: the same to the byte, and finding sectors is slow */
        if (ta->size == tb->size && !memcmp(ta->data, tb->data, (size_t)ta->size)) continue;
        n = disk_image_sector_per_track(image->type, i);
        for (s = 0; s < n; s++) {
            uint8_t da[256], db[256];
            fdc_err_t ra, rb;
            memset(da, 0, sizeof da);
            memset(db, 0, sizeof db);
            ra = gcr_read_sector(ta, da, (uint8_t)s);
            rb = gcr_read_sector(tb, db, (uint8_t)s);
            if (ra != rb || memcmp(da, db, 256)) return 0;
        }
    }
    return 1;
}

/* after a state load (or one that failed half way: use_file 1). See above; AMIC64_DRIVE_* says what happened */
int amic64_drive_rejoin(int use_file)
{
    drive_t *d = drive8();
    disk_image_t *image;
    int r, writing;

    if (d == NULL || d->image != NULL || (!d->GCR_image_loaded && !d->P64_image_loaded)) return AMIC64_DRIVE_NOTHING;
    /* saved in the middle of writing a sector: the file has that track half done, and only the state's own copy
       of it can be finished */
    writing = d->read_write_mode == 0;
    image = file_system_get_image(8, 0);
    if (image == NULL || (image->type != DISK_IMAGE_TYPE_D64 && image->type != DISK_IMAGE_TYPE_G64
                          && image->type != DISK_IMAGE_TYPE_P64)) return AMIC64_DRIVE_ALONE;
    if (image->type == DISK_IMAGE_TYPE_P64) {        /* written as a whole, so only the file's own will do */
        if (!use_file) return AMIC64_DRIVE_ALONE;
        image->gcr = d->gcr;
        image->p64 = (void *)d->p64;
        if (disk_image_read_image(image) < 0) return AMIC64_DRIVE_ALONE;
        r = AMIC64_DRIVE_FILE;
    } else {
        gcr_t *file = gcr_create_image();
        int ok;
        image->p64 = (void *)d->p64;
        image->gcr = file;
        ok = disk_image_read_image(image) >= 0;
        image->gcr = d->gcr;
        if (!ok) r = AMIC64_DRIVE_ALONE;
        else if (same_disk(image, d->gcr, file, writing ? (unsigned int)d->current_half_track : 0)) r = AMIC64_DRIVE_SAME;
        else if (!use_file) r = AMIC64_DRIVE_ALONE;
        else {
            unsigned int i;
            for (i = 0; i < MAX_GCR_TRACKS; i++) {
                disk_track_t t = d->gcr->tracks[i];
                d->gcr->tracks[i] = file->tracks[i];
                file->tracks[i] = t;
            }
            r = AMIC64_DRIVE_FILE;
        }
        gcr_destroy_image(file);
        if (r == AMIC64_DRIVE_ALONE) return r;
    }
    /* as drive_image_attach() leaves it */
    d->image = image;
    d->read_only = image->read_only;
    d->GCR_dirty_track = writing && r == AMIC64_DRIVE_SAME;
    d->P64_dirty = 0;
    d->P64_image_loaded = image->type == DISK_IMAGE_TYPE_P64;
    d->GCR_image_loaded = !d->P64_image_loaded;
    d->complicated_image_loaded = image->type != DISK_IMAGE_TYPE_D64;
    if (r == AMIC64_DRIVE_FILE) {
        drive_set_half_track(d->current_half_track, d->side, d);
        /* another disk as far as the 1541 knows (the write protect light blinks): its memory has the old disk's
           block map, and its next save would go over what's newer */
        d->attach_clk = diskunit_clk[0];
        if (d->detach_clk > (CLOCK)0) d->attach_detach_clk = diskunit_clk[0];
    }
    log_message(LOG_DEFAULT, "AmiC64: drive 8 has its disk image back (%s)",
                r == AMIC64_DRIVE_FILE ? "the file is newer: read again" : "same data");
    return r;
}

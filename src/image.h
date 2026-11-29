#ifndef DRP_IMAGE_H
#define DRP_IMAGE_H

#include <stdbool.h>

#include "config.h"

/* Uploads album art to the configured image host and returns the uploaded
 * URL. Results are cached for the last three distinct art URLs. */
char *image_upload(const Config *config, const char *art_url);

void image_cache_clear(void);

#endif /* DRP_IMAGE_H */

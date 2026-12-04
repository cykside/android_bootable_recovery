/*
**  Copyright 2002-2003 University of Illinois Board of Trustees
**  Copyright 2002-2003 Mark D. Roth
**  All rights reserved.
**
**  internal.h - internal header file for libtar
**
**  Mark D. Roth <roth@uiuc.edu>
**  Campus Information Technologies and Educational Services
**  University of Illinois at Urbana-Champaign
*/

#include <config.h>
#include <compat.h>

#include <libtar.h>

/* Per-file TLS cleanup helpers called by libtar_free_thread_cache(). */
void tar_append_free_thread_buffer(void);
void tar_extract_free_thread_buffer(void);
void mkdirhier_free_cache(void);


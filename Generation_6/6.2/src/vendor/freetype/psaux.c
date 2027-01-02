#define FT2_BUILD_LIBRARY
/****************************************************************************
 *
 * psaux.c
 *
 *   FreeType auxiliary PostScript driver component (body only).
 *
 * Copyright (C) 1996-2024 by
 * David Turner, Robert Wilhelm, and Werner Lemberg.
 *
 * This file is part of the FreeType project, and may only be used,
 * modified, and distributed under the terms of the FreeType project
 * license, LICENSE.TXT.  By continuing to use, modify, or distribute
 * this file you indicate that you have read the license and
 * understand and accept it fully.
 *
 */


#define FT_MAKE_OPTION_SINGLE_OBJECT

#include "afmparse.inc.h"
#include "psauxmod.inc.h"
#include "psconv.inc.h"
#include "psobjs.inc.h"
#include "t1cmap.inc.h"
#include "t1decode.inc.h"
#include "cffdecode.inc.h"

#include "psarrst.inc.h"
#include "psblues.inc.h"
#include "pserror.inc.h"
#include "psfont.inc.h"
#include "psft.inc.h"
#include "pshints.inc.h"
#include "psintrp.inc.h"
#include "psread.inc.h"
#include "psstack.inc.h"


/* END */

#define FT2_BUILD_LIBRARY
/****************************************************************************
 *
 * sfnt.c
 *
 *   Single object library component.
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

#include "pngshim.inc.h"
#include "sfdriver.inc.h"
#include "sfobjs.inc.h"
#include "sfwoff.inc.h"
#include "sfwoff2.inc.h"
#include "ttbdf.inc.h"
#include "ttcmap.inc.h"
#include "ttcolr.inc.h"
#include "ttcpal.inc.h"
#include "ttsvg.inc.h"

#include "ttgpos.inc.h"
#include "ttkern.inc.h"
#include "ttload.inc.h"
#include "ttmtx.inc.h"
#include "ttpost.inc.h"
#include "ttsbit.inc.h"
#include "woff2tags.inc.h"


/* END */

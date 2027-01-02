#define FT2_BUILD_LIBRARY
/****************************************************************************
 *
 * ftbase.c
 *
 *   Single object library component (body only).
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


#define  FT_MAKE_OPTION_SINGLE_OBJECT

#include "ftadvanc.inc.h"
#include "ftcalc.inc.h"
#include "ftcolor.inc.h"
#include "ftdbgmem.inc.h"
#include "fterrors.inc.h"
#include "ftfntfmt.inc.h"
#include "ftgloadr.inc.h"
#include "fthash.inc.h"
#include "ftlcdfil.inc.h"
#include "ftmac.inc.h"
#include "ftobjs.inc.h"
#include "ftoutln.inc.h"
#include "ftpsprop.inc.h"
#include "ftrfork.inc.h"
#include "ftsnames.inc.h"
#include "ftstream.inc.h"
#include "fttrigon.inc.h"
#include "ftutil.inc.h"


/* END */

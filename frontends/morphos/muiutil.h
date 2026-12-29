/*
 * Copyright 2009 Ilkka Lehtoranta <ilkleht@isoveli.org>
 * Copyright 2026 The NetSurf MorphOS port contributors
 *
 * This file is part of NetSurf, http://www.netsurf-browser.org/
 *
 * NetSurf is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 2 of the License.
 *
 * NetSurf is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/**
 * \file
 * MUI glue: dispatcher and hook gates, notification callbacks, text helpers.
 */

#ifndef NETSURF_MORPHOS_MUIUTIL_H
#define NETSURF_MORPHOS_MUIUTIL_H

#include <stdbool.h>
#include <stddef.h>

#include <exec/types.h>
#include <exec/memory.h>
#include <emul/emulinterface.h>
#include <emul/emulregs.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <libraries/mui.h>
#include <utility/hooks.h>

#include <proto/alib.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>

#ifndef MAKE_ID
#define MAKE_ID(a, b, c, d) \
	((ULONG)(a) << 24 | (ULONG)(b) << 16 | (ULONG)(c) << 8 | (ULONG)(d))
#endif

/**
 * Declare name##_gate, callable from 68k ABI code, for the class dispatcher
 *  static ULONG name(struct IClass *cl, Object *obj, Msg msg)
 */
#define NS_DISPATCHER(name)						\
	static ULONG name(struct IClass *cl, Object *obj, Msg msg);	\
	static ULONG name##_trap(void)					\
	{								\
		return name((struct IClass *)REG_A0, (Object *)REG_A2,	\
				(Msg)REG_A1);				\
	}								\
	static struct EmulLibEntry name##_gate = {			\
		TRAP_LIB, 0, (void (*)(void))name##_trap		\
	}

/** callback for ns_notify() */
typedef void (*ns_callback)(void *pw, ULONG arg);

extern Object *ns_app;

/** call fn(pw, arg) from the GUI whenever attr of obj changes to value */
void ns_notify(Object *obj, ULONG attr, ULONG value, ns_callback fn,
		void *pw, ULONG arg);

ULONG ns_getv(Object *obj, ULONG attr);

/** a translated message in the system encoding, valid until exit */
const char *ns_msg(const char *key);
void ns_msg_free(void);

Object *ns_button(const char *label, const char *help);
Object *ns_label(const char *label);

/** convert UTF-8 for display by MUI, the result must be freed */
char *ns_to_local(const char *utf8);

/** OK requester, both strings in the system encoding */
void ns_warn(const char *title, const char *detail);

/** ask for a file name; the malloc()ed result is NULL when cancelled */
char *ns_ask_file(Object *win, const char *title, const char *drawer,
		const char *file, bool save);

/** true if there is no such file or the user agrees to replace it */
bool ns_may_overwrite(Object *win, const char *path);

#endif

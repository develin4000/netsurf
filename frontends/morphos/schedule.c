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

#include <stdint.h>
#include <stdlib.h>

#include <nsutils/time.h>

#include "morphos/gui.h"

struct entry {
	struct entry *next;
	uint64_t when;
	void (*callback)(void *p);
	void *p;
};

/* sorted, soonest first */
static struct entry *queue;

nserror ns_schedule(int t, void (*callback)(void *p), void *p)
{
	struct entry **link = &queue, *e;

	/* there is only ever one entry for a callback and context */
	while ((e = *link) != NULL) {
		if (e->callback == callback && e->p == p) {
			*link = e->next;
			free(e);
			break;
		}
		link = &e->next;
	}
	if (t < 0) {
		return NSERROR_OK;
	}

	e = malloc(sizeof(*e));
	if (e == NULL) {
		return NSERROR_NOMEM;
	}
	nsu_getmonotonic_ms(&e->when);
	e->when += t;
	e->callback = callback;
	e->p = p;

	for (link = &queue; *link != NULL && (*link)->when <= e->when;
			link = &(*link)->next) {
	}
	e->next = *link;
	*link = e;
	return NSERROR_OK;
}

int ns_schedule_run(void)
{
	uint64_t start, now;

	nsu_getmonotonic_ms(&start);

	/* Entries added by callbacks are due after start at the earliest, so
	 * this terminates; the time limit keeps the GUI responsive.
	 */
	while (queue != NULL && queue->when <= start) {
		struct entry *e = queue;

		queue = e->next;
		e->callback(e->p);
		free(e);

		nsu_getmonotonic_ms(&now);
		if (now > start + 100) {
			break;
		}
	}
	if (queue == NULL) {
		return -1;
	}
	nsu_getmonotonic_ms(&now);
	if (queue->when <= now) {
		return 0;
	}
	return queue->when - now > 60000 ? 60000 : (int)(queue->when - now);
}

void ns_schedule_fini(void)
{
	while (queue != NULL) {
		struct entry *e = queue;

		queue = e->next;
		free(e);
	}
}

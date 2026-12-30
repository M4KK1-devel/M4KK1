/*
 * M4KK1 4P1 - automission.c
 * Description: automission command - lists registered periodic missions from
 *              /etc/automission AND evaluates Autonomous Blueprint rules
 *              (/export/cfg/autonomous.cfg) against real RTC time/day and the
 *              shared Calendar database (/export/cfg/calendar.db), posting
 *              live desktop notifications via m4k_notify_post().
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"
#include "am_sched.h"

#define AM_AUT_CFG   "/export/cfg/autonomous.cfg"
#define AM_CAL_DB    "/export/cfg/calendar.db"

struct am_entry {
	const char *name;
	const char *sched;
	const char *desc;
};

static const struct am_entry am_tasks[] = {
	{ "build-check",   "every 5h",   "rebuild kernel + smoke boot" },
	{ "sync-upstream", "daily 22:00", "push ahead branch, rotate main" },
	{ "log-rotate",    "weekly Thu", "rotate /var/log/messages" },
};

static int am_dow(int y, int m, int d)
{
	static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
	if (m < 3) y--;
	return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

/* Check /export/cfg/calendar.db for any event matching YYYY-MM-DD */
static int am_check_calendar_today(int y, int m, int d, char *first_ev, int cap)
{
	if (first_ev && cap > 0) first_ev[0] = '\0';
	int fd = musr_sc_open(AM_CAL_DB, O_RDONLY);
	if (fd < 0) return 0;

	static char cbuf[1024];
	int n = musr_sc_read(fd, cbuf, (int)sizeof(cbuf) - 1);
	musr_sc_close(fd);
	if (n <= 0) return 0;
	cbuf[n] = '\0';

	char key[12];
	key[0] = (char)('0' + (y / 1000) % 10);
	key[1] = (char)('0' + (y / 100) % 10);
	key[2] = (char)('0' + (y / 10) % 10);
	key[3] = (char)('0' + y % 10);
	key[4] = '-';
	key[5] = (char)('0' + m / 10);
	key[6] = (char)('0' + m % 10);
	key[7] = '-';
	key[8] = (char)('0' + d / 10);
	key[9] = (char)('0' + d % 10);
	key[10] = '|';
	key[11] = '\0';

	int matches = 0;
	int i = 0;
	while (i < n) {
		int ls = i;
		while (i < n && cbuf[i] != '\n') i++;
		int le = i;
		if (i < n) i++;
		if (le - ls > 12 && musr_strncmp(cbuf + ls, key, 11) == 0) {
			if (matches == 0 && first_ev && cap > 1) {
				int p2 = ls + 11;
				while (p2 < le && cbuf[p2] != '|') p2++;
				if (p2 + 1 < le) {
					int tl = le - (p2 + 1);
					if (tl > cap - 1) tl = cap - 1;
					for (int k = 0; k < tl; k++)
						first_ev[k] = cbuf[p2 + 1 + k];
					first_ev[tl] = '\0';
				}
			}
			matches++;
		}
	}
	return matches;
}

static void am_eval_blueprint(int force_notify)
{
	char sched[32];
	musr_strncpy(sched, "weekday_0520", sizeof(sched) - 1);
	sched[sizeof(sched) - 1] = '\0';
	int cal_branch_cfg = 1;
	int nodes_enabled = 6;

	int fd = musr_sc_open(AM_AUT_CFG, O_RDONLY);
	if (fd >= 0) {
		static char abuf[256];
		int n = musr_sc_read(fd, abuf, (int)sizeof(abuf) - 1);
		musr_sc_close(fd);
		if (n > 0) {
			abuf[n] = '\0';
			int i = 0;
			while (i < n) {
				int ls = i;
				while (i < n && abuf[i] != '\n') i++;
				int le = i;
				if (i < n) i++;
				if (le - ls > 9 && musr_strncmp(abuf + ls, "schedule=", 9) == 0) {
					int vl = le - (ls + 9);
					if (vl > (int)sizeof(sched) - 1) vl = (int)sizeof(sched) - 1;
					for (int k = 0; k < vl; k++) sched[k] = abuf[ls + 9 + k];
					sched[vl] = '\0';
				} else if (le - ls > 11 && musr_strncmp(abuf + ls, "cal_branch=", 11) == 0) {
					cal_branch_cfg = (abuf[ls + 11] == 't' || abuf[ls + 11] == '1');
				} else if (le - ls > 6 && musr_strncmp(abuf + ls, "nodes=", 6) == 0) {
					nodes_enabled = 0;
					for (int k = ls + 6; k < le; k++)
						if (abuf[k] == '1') nodes_enabled++;
				}
			}
		}
	}

	uint32_t rt[6];
	int y = 2027, m = 7, d = 27, hh = 5, mm = 20;
	if (musr_sc_rtcread(rt) == 0 && rt[0] >= 2020u && rt[1] >= 1u && rt[1] <= 12u) {
		y = (int)rt[0]; m = (int)rt[1]; d = (int)rt[2];
		hh = (int)rt[3]; mm = (int)rt[4];
	}
	int wd = am_dow(y, m, d);
	static const char *const wdn[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

	char matched_ev[44];
	int cal_hits = am_check_calendar_today(y, m, d, matched_ev, sizeof(matched_ev));
	int cal_true = (cal_hits > 0) && cal_branch_cfg;
	int time_match = (wd >= 1 && wd <= 5 && hh >= 5 && (hh > 5 || mm >= 20));

	c_ylw();
	out_puts("\n[Blueprint] Autonomous Rule Evaluator\n");
	c_wht();
	out_puts("  schedule: "); out_puts(sched);
	out_puts("  day="); out_puts(wdn[wd]);
	out_puts("  time=");
	if (hh < 10) out_putc('0');
	print_u32((uint32_t)hh);
	out_putc(':');
	if (mm < 10) out_putc('0');
	print_u32((uint32_t)mm);
	out_puts("  nodes=");
	print_u32((uint32_t)nodes_enabled);
	out_puts("\n");

	out_puts("  Check Calendar ("); out_puts(AM_CAL_DB); out_puts("): ");
	if (cal_true) {
		c_grn();
		out_puts("TRUE (");
		print_u32((uint32_t)cal_hits);
		out_puts(" event(s)");
		if (matched_ev[0]) { out_puts(": "); out_puts(matched_ev); }
		out_puts(")\n");
	} else {
		c_ylw();
		out_puts("FALSE (no matching events)\n");
	}
	c_wht();

	if (force_notify || cal_true || time_match) {
		struct m4k_bus_notification bn;
		memset(&bn, 0, sizeof(bn));
		bn.id = 9102u;
		bn.flags = M4K_NOTIFY_F_DONE;
		musr_strncpy(bn.app, "Autonomous", sizeof(bn.app) - 1);
		musr_strncpy(bn.title,
		             cal_true ? "Calendar: Blueprint Matched"
		                      : "Autonomous: Executed",
		             sizeof(bn.title) - 1);
		if (cal_true && matched_ev[0]) {
			musr_strncpy(bn.body, matched_ev, sizeof(bn.body) - 1);
		} else {
			musr_strncpy(bn.body, "Blueprint rule evaluated via automission",
			             sizeof(bn.body) - 1);
		}
		(void)m4k_notify_post(&bn);
		c_grn();
		out_puts("  action: posted live notification via m4k_notify_post()\n");
		c_wht();
	}
}

/**
 * musr_cmd_automission - list automissions & evaluate Autonomous Blueprint rules
 * @ac: argument count
 * @av: argument vector
 *
 * Return: void
 */
void musr_cmd_automission(int ac, char **av)
{
	int eval_only = (ac >= 2 && (musr_strcmp(av[1], "run") == 0
	                             || musr_strcmp(av[1], "eval") == 0));
	if (eval_only) {
		am_eval_blueprint(1);
		return;
	}

	struct am_sched reg[AM_MAX_ENTRIES];
	int nreg = am_sched_load(reg, AM_MAX_ENTRIES);

	c_ylw();
	out_puts("mission          schedule         next run in\n");
	c_wht();

	for (int i = 0; i < nreg; i++) {
		out_puts(reg[i].name);
		out_puts("  daily ");
		if (reg[i].hh < 10)
			out_putc('0');
		print_u32(reg[i].hh);
		out_putc(':');
		if (reg[i].mm < 10)
			out_putc('0');
		print_u32(reg[i].mm);
		out_puts("  in ");
		am_print_hhmmss(am_countdown_secs(reg[i].hh,
						 reg[i].mm));
		out_puts("\n");
	}

	for (unsigned i = 0;
	     i < sizeof(am_tasks) / sizeof(am_tasks[0]); i++) {
		out_puts(am_tasks[i].name);
		out_puts("  ");
		out_puts(am_tasks[i].sched);
		out_puts("  ");
		out_puts(am_tasks[i].desc);
		out_puts("\n");
	}

	if (nreg == 0) {
		c_ylw();
		out_puts("(no scheduled missions; use: backup -s HH:MM or automission run)\n");
		c_wht();
	}

	am_eval_blueprint(0);
}

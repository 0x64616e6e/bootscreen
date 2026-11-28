/*-
 * SPDX-License-Identifier: MIT
 *
 * Native FreeBSD boot screen: efidrm display, evdev input and a small
 * SOCK_SEQPACKET control protocol. Visual assets originate in Este's
 * bootscreen spike; all operating-system integration is native FreeBSD.
 */

#include <sys/param.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/reboot.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <dev/evdev/input.h>
#include <dev/evdev/input-event-codes.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "efidrm_abi.h"
#include "assets.h"

#define GROUND 0x000000u
#define INK 0xE8E6DFu
#define DIM 0x85887Cu
#define OFF 0x3A3D34u
#define ACCENT 0xFFB000u
#define ALERT 0xFF8A65u
#define SCREEN_STAGE 6
#define NKBD 16
#define NLINES 256
#define MAX_REQUEST 1024

enum { S_OFF, S_RUN, S_OK, S_FAIL };
enum { V_ICONS, V_LINES };
enum { L_INFO, L_WARN, L_ERROR };
enum { HOLD_NONE, HOLD_REBOOT, HOLD_POWEROFF, HOLD_STAY };

struct line {
	double t;
	int kind;
	char text[232];
};

static const char *const labels[NSTAGE] = {
	"the machine", "the boot disk", "the system", "your data",
	"the network", "services", "the screen"
};

static struct {
	int state;
	double since;
	char text[200];
} stage[NSTAGE];
static struct line lines[NLINES];
static unsigned nlines;
static int view = V_ICONS;
static int failed;
static char why[232];
static int hold_action = HOLD_NONE;
static double hold_until;
static int held;
static int done;
static int listen_fd = -1;
static FILE *event_log;

static struct {
	uint32_t *px;
	int w, h, pitch;
} fb;

static struct {
	int fd;
	uint32_t conn, crtc, fbid, handle;
	struct drm_mode_modeinfo mode;
	size_t size;
	int shown;
} drm = { .fd = -1 };

static int kbd[NKBD];
static char kbd_name[NKBD][24];
static int nkbd;

static double
now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (ts.tv_sec + ts.tv_nsec / 1e9);
}

static const char *
env_or(const char *name, const char *fallback)
{
	const char *value = getenv(name);

	return (value && *value ? value : fallback);
}

static void
add_line(int kind, const char *text)
{
	struct line *line = &lines[nlines++ % NLINES];

	line->t = now();
	line->kind = kind;
	snprintf(line->text, sizeof(line->text), "%s", text);
	if (event_log != NULL) {
		fprintf(event_log, "%7.2f %s\n", line->t, text);
		fflush(event_log);
	}
}

static void
sayf(int kind, const char *fmt, ...)
{
	char text[232];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(text, sizeof(text), fmt, ap);
	va_end(ap);
	add_line(kind, text);
}

static void
fill(int x, int y, int w, int h, uint32_t colour)
{
	int i, j;

	for (j = y < 0 ? 0 : y; j < y + h && j < fb.h; j++)
		for (i = x < 0 ? 0 : x; i < x + w && i < fb.w; i++)
			fb.px[j * fb.pitch + i] = colour;
}

static uint32_t
mix(uint32_t a, uint32_t b, unsigned t)
{
	unsigned r = ((a >> 16 & 255) * (255 - t) + (b >> 16 & 255) * t) / 255;
	unsigned g = ((a >> 8 & 255) * (255 - t) + (b >> 8 & 255) * t) / 255;
	unsigned bl = ((a & 255) * (255 - t) + (b & 255) * t) / 255;

	return (r << 16 | g << 8 | bl);
}

static void
mask(int x, int y, const unsigned char *m, int w, int h, uint32_t colour)
{
	int i, j;

	for (j = 0; j < h; j++) {
		if (y + j < 0 || y + j >= fb.h)
			continue;
		for (i = 0; i < w; i++) {
			unsigned a = m[j * w + i];
			uint32_t *p;

			if (!a || x + i < 0 || x + i >= fb.w)
				continue;
			p = &fb.px[(y + j) * fb.pitch + x + i];
			*p = mix(*p, colour, a);
		}
	}
}

static unsigned
utf8(const char **s)
{
	const unsigned char *p = (const unsigned char *)*s;
	unsigned c = *p++;
	int n = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;

	if (n)
		c &= 0x3F >> n;
	while (n-- && (*p & 0xC0) == 0x80)
		c = c << 6 | (*p++ & 0x3F);
	*s = (const char *)p;
	return (c);
}

static int
cells(const char *s)
{
	int n = 0;

	while (*s) {
		utf8(&s);
		n++;
	}
	return (n);
}

static int
text(int x, int y, const char *s, uint32_t colour, int max_cells)
{
	int n;

	for (n = 0; *s; n++) {
		unsigned cp = utf8(&s);
		int g = -1, i;

		if (max_cells > 0 && n == max_cells - 1 && *s)
			cp = 0x2026;
		if (cp >= 32 && cp < 127)
			g = cp - 32;
		else
			for (i = 95; i < NGLYPH; i++)
				if (glyph_cp[i] == cp)
					g = i;
		if (g < 0)
			g = '?' - 32;
		mask(x, y, glyphs[g], CELL_W, CELL_H, colour);
		x += CELL_W;
		if (cp == 0x2026 && max_cells > 0 && n == max_cells - 1)
			break;
	}
	return (x);
}

static void
centred(int y, const char *s, uint32_t colour)
{
	int max = fb.w / CELL_W - 4;
	int n = cells(s);

	if (n > max)
		n = max;
	text((fb.w - n * CELL_W) / 2, y, s, colour, max);
}

static uint32_t
icon_colour(int i, double t)
{
	double phase, k;

	switch (stage[i].state) {
	case S_OK:
		return (INK);
	case S_FAIL:
		return (ALERT);
	case S_RUN:
		phase = (t - stage[i].since) / 1.4;
		phase -= (long)phase;
		k = phase < 0.5 ? phase * 2 : 2 - phase * 2;
		return (mix(OFF, ACCENT, 70 + (unsigned)(k * 185)));
	default:
		return (OFF);
	}
}

static void
icons_at(int x, int y, double t)
{
	int i;

	for (i = 0; i < NSTAGE; i++)
		mask(x + i * (ICON + ICON_GAP), y, icons[i], ICON, ICON,
		    icon_colour(i, t));
}

static int
running(void)
{
	int i, r = -1;

	for (i = 0; i < NSTAGE; i++)
		if (stage[i].state == S_RUN &&
		    (r < 0 || stage[i].since >= stage[r].since))
			r = i;
	return (r);
}

static int
countdown(double t)
{
	if (hold_until <= 0 || held)
		return (-1);
	return ((int)(hold_until - t + 0.999));
}

static void
draw_header(int bx, int by)
{
	char title[] = "Este Workstation";
	int width = cells(title) * CELL_W;
	int x = bx + (BOX_W - width) / 2;

	text(x, by + 43, title, ACCENT, 0);
}

static void
draw_icons(double t)
{
	int bx = (fb.w - BOX_W) / 2;
	int by = (fb.h - BOX_H) / 2;
	int y = by + ROW_Y + ICON + 22;
	int r = running();
	char s[320];

	draw_header(bx, by);
	icons_at(bx + ROW_X, by + ROW_Y, t);
	if (failed) {
		int n = countdown(t);

		centred(y, why, ALERT);
		if (n >= 0)
			snprintf(s, sizeof(s),
			    "Restarting in %d s. Any key: stay and read.", n);
		else
			snprintf(s, sizeof(s),
			    "Esc: the messages · R: restart · P: power off");
		centred(y + CELL_H + 6, s, DIM);
	} else if (r >= 0) {
		int secs = (int)(t - stage[r].since);

		if (stage[r].text[0]) {
			if (secs >= 3)
				snprintf(s, sizeof(s), "%s · %d s", stage[r].text, secs);
			else
				snprintf(s, sizeof(s), "%s", stage[r].text);
			centred(y, s, DIM);
		} else if (secs >= 3) {
			snprintf(s, sizeof(s), "waiting for %s · %d s",
			    labels[r], secs);
			centred(y, s, DIM);
		}
		if (secs >= 8)
			centred(y + CELL_H + 6, "Esc: the messages", OFF);
	}
}

static void
draw_lines(double t)
{
	const int margin = 24;
	const int top = margin + ICON + 20;
	int rows = (fb.h - top - margin) / CELL_H;
	int cols = (fb.w - 2 * margin) / CELL_W;
	int y = top, avail = rows;
	unsigned have, first, last, i;

	icons_at(margin, margin, t);
	text(fb.w - margin - cells("Esc: back") * CELL_W,
	    margin + (ICON - CELL_H) / 2, "Esc: back", OFF, 0);
	if (failed) {
		char s[320];
		int n = countdown(t);

		text(margin, y, why, ALERT, cols);
		y += CELL_H;
		if (n >= 0)
			snprintf(s, sizeof(s),
			    "Restarting in %d s. Any key: stay and read.", n);
		else
			snprintf(s, sizeof(s), "R: restart · P: power off");
		text(margin, y, s, DIM, cols);
		y += CELL_H * 2;
		avail -= 3;
	}
	have = nlines < NLINES ? nlines : NLINES;
	first = have > (unsigned)avail ? have - avail : 0;
	last = have;
	for (i = first; i < last; i++) {
		struct line *line = &lines[(nlines - have + i) % NLINES];
		char ts[16];
		int x;

		snprintf(ts, sizeof(ts), "%7.2f ", line->t);
		x = text(margin, y, ts, OFF, 0);
		text(x, y, line->text,
		    line->kind == L_ERROR ? ALERT :
		    line->kind == L_WARN ? DIM : INK, cols - 8);
		y += CELL_H;
	}
	(void)t;
}

static void
draw(double t)
{
	fill(0, 0, fb.w, fb.h, GROUND);
	if (view == V_ICONS)
		draw_icons(t);
	else
		draw_lines(t);
}

static void
drm_close(void)
{
	if (drm.fd < 0)
		return;
	if (fb.px != NULL)
		munmap(fb.px, drm.size);
	if (drm.fbid != 0) {
		struct drm_mode_closefb closefb = { .fb_id = drm.fbid };

		ioctl(drm.fd, DRM_IOCTL_MODE_CLOSEFB, &closefb);
	}
	if (drm.handle != 0) {
		struct drm_mode_destroy_dumb destroy = { .handle = drm.handle };

		ioctl(drm.fd, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy);
	}
	close(drm.fd);
	memset(&drm, 0, sizeof(drm));
	drm.fd = -1;
	fb.px = NULL;
}

static int
drm_open(void)
{
	struct drm_mode_card_res res = {0};
	struct drm_mode_get_connector c;
	struct drm_mode_get_encoder e;
	struct drm_mode_create_dumb d;
	struct drm_mode_fb_cmd f;
	struct drm_mode_map_dumb m;
	struct drm_version version = {0};
	uint32_t crtcs[8] = {0}, conns[16] = {0}, encs[8] = {0};
	struct drm_mode_modeinfo modes[64];
	char name[32] = "";
	const char *path = env_or("BOOTSCREEN_CARD", "/dev/dri/card0");
	unsigned i, k;
	int fd;

	fd = open(path, O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return (-1);
	if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) < 0)
		goto error;
	res.count_fbs = 0;
	res.count_encoders = 0;
	if (res.count_crtcs > 8)
		res.count_crtcs = 8;
	if (res.count_connectors > 16)
		res.count_connectors = 16;
	res.crtc_id_ptr = (uintptr_t)crtcs;
	res.connector_id_ptr = (uintptr_t)conns;
	if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) < 0 || !res.count_crtcs)
		goto error;
	for (i = 0; i < res.count_connectors && !drm.conn; i++) {
		memset(&c, 0, sizeof(c));
		c.connector_id = conns[i];
		if (ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) < 0 || !c.count_modes)
			continue;
		c.count_modes = c.count_modes > 64 ? 64 : c.count_modes;
		c.modes_ptr = (uintptr_t)modes;
		c.count_encoders = 8;
		c.encoders_ptr = (uintptr_t)encs;
		if (ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) < 0 ||
		    c.connection != 1 || !c.count_modes)
			continue;
		drm.conn = conns[i];
		drm.mode = modes[0];
		for (k = 0; k < c.count_modes; k++)
			if (modes[k].type & DRM_MODE_TYPE_PREFERRED) {
				drm.mode = modes[k];
				break;
			}
		memset(&e, 0, sizeof(e));
		e.encoder_id = c.encoder_id;
		if (c.encoder_id && ioctl(fd, DRM_IOCTL_MODE_GETENCODER, &e) == 0)
			drm.crtc = e.crtc_id;
		if (!drm.crtc)
			drm.crtc = crtcs[0];
	}
	if (!drm.conn)
		goto error;
	memset(&d, 0, sizeof(d));
	d.width = drm.mode.hdisplay;
	d.height = drm.mode.vdisplay;
	d.bpp = 32;
	if (ioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &d) < 0)
		goto error;
	memset(&f, 0, sizeof(f));
	f.width = d.width;
	f.height = d.height;
	f.pitch = d.pitch;
	f.bpp = 32;
	f.depth = 24;
	f.handle = d.handle;
	if (ioctl(fd, DRM_IOCTL_MODE_ADDFB, &f) < 0)
		goto error;
	memset(&m, 0, sizeof(m));
	m.handle = d.handle;
	if (ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &m) < 0)
		goto error;
	fb.px = mmap(NULL, d.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, m.offset);
	if (fb.px == MAP_FAILED)
		goto error;
	fb.w = d.width;
	fb.h = d.height;
	fb.pitch = d.pitch / 4;
	drm.fd = fd;
	drm.handle = d.handle;
	drm.fbid = f.fb_id;
	drm.size = d.size;
	ioctl(fd, DRM_IOCTL_DROP_MASTER, 0);
	version.name = name;
	version.name_len = sizeof(name) - 1;
	ioctl(fd, DRM_IOCTL_VERSION, &version);
	sayf(L_INFO, "the display: %ux%u (%s)", fb.w, fb.h,
	    name[0] ? name : path);
	return (0);
error:
	close(fd);
	return (-1);
}

static int
drm_replaced(void)
{
	struct drm_mode_crtc c = { .crtc_id = drm.crtc };

	return (drm.shown && ioctl(drm.fd, DRM_IOCTL_MODE_GETCRTC, &c) == 0 &&
	    c.fb_id && c.fb_id != drm.fbid);
}

static int
drm_show(void)
{
	struct drm_mode_crtc c;

	if (drm_replaced()) {
		stage[SCREEN_STAGE].state = S_OK;
		sayf(L_INFO, "the display: another picture is on it now");
		return (1);
	}
	if (ioctl(drm.fd, DRM_IOCTL_SET_MASTER, 0) < 0 && errno == EBUSY)
		return (0);
	memset(&c, 0, sizeof(c));
	c.crtc_id = drm.crtc;
	c.fb_id = drm.fbid;
	c.set_connectors_ptr = (uintptr_t)&drm.conn;
	c.count_connectors = 1;
	c.mode = drm.mode;
	c.mode_valid = 1;
	if (ioctl(drm.fd, DRM_IOCTL_MODE_SETCRTC, &c) == 0)
		drm.shown = 1;
	ioctl(drm.fd, DRM_IOCTL_DROP_MASTER, 0);
	return (0);
}

#define HAS(bits, k) ((bits)[(k) / (8 * sizeof(long))] >> \
	((k) % (8 * sizeof(long))) & 1)

static void
scan_keyboards(void)
{
	DIR *dir = opendir("/dev/input");
	struct dirent *entry;

	if (dir == NULL)
		return;
	while ((entry = readdir(dir)) != NULL && nkbd < NKBD) {
		char path[64];
		unsigned long bits[KEY_MAX / (8 * sizeof(long)) + 1] = {0};
		int fd, i, known = 0;

		if (strncmp(entry->d_name, "event", 5) != 0)
			continue;
		for (i = 0; i < nkbd; i++)
			if (strcmp(kbd_name[i], entry->d_name) == 0)
				known = 1;
		if (known)
			continue;
		snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);
		fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0)
			continue;
		if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0 ||
		    !HAS(bits, KEY_ESC) || !HAS(bits, KEY_R)) {
			close(fd);
			continue;
		}
		kbd[nkbd] = fd;
		snprintf(kbd_name[nkbd++], sizeof(kbd_name[0]), "%s", entry->d_name);
	}
	closedir(dir);
}

static void
power_action(int action)
{
	sync();
	if (action == HOLD_REBOOT)
		reboot(RB_AUTOBOOT);
	else if (action == HOLD_POWEROFF)
		reboot(RB_POWEROFF);
}

static void
key(int code)
{
	if (failed && hold_until > 0 && !held) {
		held = 1;
		hold_until = 0;
		if (code != KEY_R && code != KEY_P)
			return;
	}
	if (failed && code == KEY_R) {
		power_action(HOLD_REBOOT);
		return;
	}
	if (failed && code == KEY_P) {
		power_action(HOLD_POWEROFF);
		return;
	}
	if (code == KEY_ESC || code == KEY_K) {
		view = view == V_ICONS ? V_LINES : V_ICONS;
	}
}

static void
fail_now(int i, const char *text)
{
	if (i < 0)
		i = running();
	if (i < 0)
		i = SCREEN_STAGE - 1;
	stage[i].state = S_FAIL;
	failed = 1;
	if (text && *text)
		snprintf(why, sizeof(why), "%s", text);
	else if (!why[0])
		snprintf(why, sizeof(why), "The start stopped at %s.", labels[i]);
	add_line(L_ERROR, why);
	view = V_LINES;
}

static int
valid_text(const char *s)
{
	const unsigned char *p = (const unsigned char *)s;

	while (*p) {
		unsigned c, min;
		int n, i;

		if (*p < 0x80) {
			if (*p < 0x20 || *p == 0x7f)
				return (0);
			p++;
			continue;
		}
		if ((*p & 0xe0) == 0xc0) {
			c = *p & 0x1f;
			n = 1;
			min = 0x80;
		} else if ((*p & 0xf0) == 0xe0) {
			c = *p & 0x0f;
			n = 2;
			min = 0x800;
		} else if ((*p & 0xf8) == 0xf0) {
			c = *p & 0x07;
			n = 3;
			min = 0x10000;
		} else {
			return (0);
		}
		p++;
		for (i = 0; i < n; i++, p++) {
			if ((*p & 0xc0) != 0x80)
				return (0);
			c = c << 6 | (*p & 0x3f);
		}
		if (c < min || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
			return (0);
	}
	return (1);
}

static char *
token(char **p)
{
	char *start;

	while (**p == ' ')
		(*p)++;
	if (!**p)
		return (NULL);
	start = *p;
	while (**p && **p != ' ')
		(*p)++;
	if (**p)
		*(*p)++ = '\0';
	return (start);
}

static void
response(int fd, const char *code, const char *text)
{
	char reply[128];

	snprintf(reply, sizeof(reply), "%s%s%s\n", code,
	    text ? " " : "", text ? text : "");
	send(fd, reply, strlen(reply), 0);
}

static void
handle_request(int fd, char *request)
{
	char *p = request;
	char *cmd = token(&p);

	if (cmd == NULL || strcmp(cmd, "V1") != 0) {
		response(fd, "ERR", "SYNTAX expected V1");
		return;
	}
	cmd = token(&p);
	if (cmd == NULL) {
		response(fd, "ERR", "SYNTAX missing command");
		return;
	}
	if (strcmp(cmd, "PING") == 0) {
		response(fd, "OK", "1");
		return;
	}
	if (strcmp(cmd, "QUIT") == 0) {
		done = 1;
		response(fd, "OK", NULL);
		return;
	}
	if (strcmp(cmd, "STAGE") == 0) {
		char *name = token(&p);
		char *state = token(&p);
		int i;

		if (name == NULL || state == NULL || !valid_text(p)) {
			response(fd, "ERR", "SYNTAX bad stage");
			return;
		}
		for (i = 0; i < NSTAGE; i++)
			if (strcmp(stage_names[i], name) == 0 ||
			    (i == 3 && strcmp(name, "data") == 0))
				break;
		if (i == NSTAGE) {
			response(fd, "ERR", "SYNTAX unknown stage");
			return;
		}
		if (i == SCREEN_STAGE && strcmp(state, "ok") == 0) {
			response(fd, "ERR", "STATE screen needs a real frame");
			return;
		}
		if (strcmp(state, "fail") == 0) {
			fail_now(i, p);
		} else if (strcmp(state, "run") == 0 || strcmp(state, "ok") == 0 ||
		    strcmp(state, "off") == 0) {
			int new_state = strcmp(state, "run") == 0 ? S_RUN :
			    strcmp(state, "ok") == 0 ? S_OK : S_OFF;

			if (stage[i].state != new_state)
				stage[i].since = now();
			stage[i].state = new_state;
			snprintf(stage[i].text, sizeof(stage[i].text), "%s", p);
			if (*p)
				sayf(L_INFO, "%s: %s", labels[i], p);
			else if (new_state == S_OK)
				sayf(L_INFO, "%s: ready", labels[i]);
		} else {
			response(fd, "ERR", "SYNTAX unknown state");
			return;
		}
	} else if (strcmp(cmd, "SAY") == 0) {
		char *channel = token(&p);
		char *level = token(&p);

		if (channel == NULL || level == NULL || !valid_text(p) ||
		    (strcmp(channel, "boot") != 0 && strcmp(channel, "rc") != 0)) {
			response(fd, "ERR", "SYNTAX bad message");
			return;
		}
		add_line(strcmp(level, "error") == 0 ? L_ERROR :
		    strcmp(level, "warn") == 0 ? L_WARN : L_INFO, p);
	} else if (strcmp(cmd, "FAIL") == 0) {
		if (!valid_text(p)) {
			response(fd, "ERR", "SYNTAX bad failure");
			return;
		}
		fail_now(-1, p);
	} else if (strcmp(cmd, "HOLD") == 0) {
		char *action = token(&p);
		char *seconds = token(&p);
		char *end;
		long secs;

		if (!failed) {
			response(fd, "ERR", "STATE no failure");
			return;
		}
		if (action == NULL || seconds == NULL || !valid_text(p)) {
			response(fd, "ERR", "SYNTAX bad hold");
			return;
		}
		secs = strtol(seconds, &end, 10);
		if (*end || secs < 0 || secs > 3600) {
			response(fd, "ERR", "SYNTAX bad seconds");
			return;
		}
		if (strcmp(action, "reboot") == 0)
			hold_action = HOLD_REBOOT;
		else if (strcmp(action, "poweroff") == 0)
			hold_action = HOLD_POWEROFF;
		else if (strcmp(action, "stay") == 0)
			hold_action = HOLD_STAY;
		else {
			response(fd, "ERR", "SYNTAX unknown action");
			return;
		}
		held = hold_action == HOLD_STAY;
		hold_until = hold_action == HOLD_STAY ? 0 : now() + secs;
	} else {
		response(fd, "ERR", "SYNTAX unknown command");
		return;
	}
	response(fd, "OK", NULL);
}

static int
client(int argc, char **argv)
{
	struct sockaddr_un address = { .sun_family = AF_UNIX };
	struct timeval timeout = { .tv_usec = 250000 };
	char request[MAX_REQUEST] = "V1";
	char reply[128];
	size_t length = 2;
	int fd, i;
	ssize_t n;

	for (i = 1; i < argc; i++) {
		int written = snprintf(request + length, sizeof(request) - length,
		    " %s", argv[i]);

		if (written < 0 || (size_t)written >= sizeof(request) - length - 1) {
			fprintf(stderr, "bootscreenctl: request too long\n");
			return (2);
		}
		length += written;
	}
	strcat(request, "\n");
	snprintf(address.sun_path, sizeof(address.sun_path), "%s",
	    env_or("BOOTSCREEN_SOCK", "/var/run/bootscreen/boot.sock"));
	fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return (1);
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
	if (connect(fd, (struct sockaddr *)&address, sizeof(address)) < 0 ||
	    send(fd, request, strlen(request), 0) < 0) {
		close(fd);
		return (1);
	}
	n = recv(fd, reply, sizeof(reply) - 1, 0);
	close(fd);
	if (n <= 0)
		return (1);
	reply[n] = '\0';
	if (strncmp(reply, "OK", 2) != 0) {
		fputs(reply, stderr);
		return (1);
	}
	return (0);
}

static int
open_socket(void)
{
	struct sockaddr_un address = { .sun_family = AF_UNIX };
	const char *path = env_or("BOOTSCREEN_SOCK", "/var/run/bootscreen/boot.sock");
	int fd;

	if (mkdir("/var/run/bootscreen", 0700) < 0 && errno != EEXIST)
		return (-1);
	unlink(path);
	fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	if (fd < 0)
		return (-1);
	snprintf(address.sun_path, sizeof(address.sun_path), "%s", path);
	if (bind(fd, (struct sockaddr *)&address, sizeof(address)) < 0 ||
	    chmod(path, 0600) < 0 || listen(fd, 8) < 0) {
		close(fd);
		return (-1);
	}
	return (fd);
}

static void
terminate(int signal)
{
	(void)signal;
	done = 1;
}

static int
screen_main(void)
{
	double last_scan = -10, last_frame = 0;
	double screen_timeout = strtod(env_or("BOOTSCREEN_SCREEN_TIMEOUT", "45"), NULL);
	int dirty = 1;

	signal(SIGPIPE, SIG_IGN);
	signal(SIGTERM, terminate);
	signal(SIGINT, terminate);
	if (mkdir("/var/run/bootscreen", 0700) < 0 && errno != EEXIST) {
		fprintf(stderr, "bootscreen: cannot create runtime directory: %s\n",
		    strerror(errno));
		return (1);
	}
	event_log = fopen("/var/run/bootscreen/events.log", "a");
	stage[0].state = S_OK;
	stage[0].since = now();
	sayf(L_INFO, "the machine: the kernel is up");
	if (drm_open() < 0) {
		fprintf(stderr, "bootscreen: cannot open the DRM display: %s\n",
		    strerror(errno));
		return (1);
	}
	draw(now());
	done = drm_show();
	last_frame = now();
	dirty = 0;
	if (!done) {
		listen_fd = open_socket();
		if (listen_fd < 0) {
			fprintf(stderr, "bootscreen: cannot create control socket: %s\n",
			    strerror(errno));
			return (1);
		}
	}
	for (; !done;) {
		struct pollfd fds[1 + NKBD];
		double t = now();
		int i, timeout;

		if (t - last_scan >= 2) {
			last_scan = t;
			scan_keyboards();
			if (running() >= 0 || hold_until > 0)
				dirty = 1;
		}
		if (stage[SCREEN_STAGE].state == S_RUN && !failed &&
		    t - stage[SCREEN_STAGE].since >= screen_timeout)
			fail_now(SCREEN_STAGE,
			    "the sign-in screen did not produce a frame");
		if (hold_until > 0 && !held && t >= hold_until)
			power_action(hold_action);
		if (dirty && t - last_frame >= 0.066) {
			draw(t);
			if (drm_show()) {
				done = 1;
				break;
			}
			last_frame = t;
			dirty = running() >= 0 || hold_until > 0;
		}
		fds[0].fd = listen_fd;
		fds[0].events = POLLIN;
		for (i = 0; i < nkbd; i++) {
			fds[i + 1].fd = kbd[i];
			fds[i + 1].events = POLLIN;
		}
		timeout = running() >= 0 || view == V_LINES ? 70 : 250;
		poll(fds, 1 + nkbd, timeout);
		if (fds[0].revents & POLLIN) {
			struct timeval tv = { .tv_usec = 10000 };
			char request[MAX_REQUEST];
			int fd = accept(listen_fd, NULL, NULL);

			if (fd >= 0) {
				ssize_t n;

				setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
				n = recv(fd, request, sizeof(request) - 1, 0);
				if (n > 0 && request[n - 1] == '\n') {
					request[--n] = '\0';
					handle_request(fd, request);
				} else if (n > 0) {
					response(fd, "ERR", "SIZE or missing newline");
				}
				close(fd);
				dirty = 1;
			}
		}
		for (i = 0; i < nkbd; i++) {
			struct input_event events[16];
			ssize_t n = read(kbd[i], events, sizeof(events));
			ssize_t k;

			if (n < 0 && errno == ENODEV) {
				close(kbd[i]);
				kbd[i] = kbd[--nkbd];
				memcpy(kbd_name[i], kbd_name[nkbd], sizeof(kbd_name[0]));
				i--;
				continue;
			}
			for (k = 0; k < (ssize_t)(n / (ssize_t)sizeof(events[0])); k++)
				if (events[k].type == EV_KEY && events[k].value == 1) {
					key(events[k].code);
					dirty = 1;
				}
		}
	}
	drm_close();
	if (listen_fd >= 0)
		close(listen_fd);
	if (event_log != NULL)
		fclose(event_log);
	return (0);
}

int
main(int argc, char **argv)
{
	const char *name = strrchr(argv[0], '/');

	name = name ? name + 1 : argv[0];
	if (strstr(name, "bootscreenctl") != NULL) {
		if (argc < 2) {
			fprintf(stderr, "usage: bootscreenctl STAGE|SAY|FAIL|HOLD|PING|QUIT ...\n");
			return (2);
		}
		return (client(argc, argv));
	}
	if (argc != 1) {
		fprintf(stderr, "usage: bootscreen\n");
		return (2);
	}
	return (screen_main());
}

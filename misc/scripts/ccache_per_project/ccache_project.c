/**************************************************************************/
/*  ccache_project.c                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

/* A ccache front end that gives each project its own cache folder.
 *
 * Installed as a program called "ccache" (and symlinked as gcc, g++, clang, em++ ... in a masquerade folder), it works
 * out which git project the current folder belongs to, points CCACHE_DIR at <root>/<project> and runs the real ccache
 * with the same argv. Worktrees of one repository share a cache because the project is named after the git common
 * directory, not after the worktree. Outside any git repository the cache is <root>/default.
 *
 *   root      $CCACHE_PROJECTS_ROOT, else /mnt/109313D2109313D2/ccaches. Must exist, or this does nothing and the real
 *             ccache runs with its own config.
 *   hot root  $CCACHE_HOT_ROOT, or the one built in (switch.sh --hot-tier), optional. When it exists the project's primary
 *             cache is <hot root>/<project> (on a fast drive) and <root>/<project> becomes its ccache "secondary storage":
 *             every stored object goes to both, a primary miss that the secondary has is copied up, and the primary can
 *             be small because whatever it drops is still in the secondary.
 *   project   $CCACHE_PROJECT, else the folder name of the repository's main work tree (the parent of the common .git
 *             directory), else "default".
 *   base_dir  CCACHE_BASEDIR is set to the folder that holds the main work tree, so a worktree next to it hits the same
 *             objects. A cache folder's own ccache.conf can still set base_dir (an environment value wins over it).
 *
 * Left alone: a build that already sets CCACHE_DIR or CCACHE_CONFIGPATH (ESPHome does) keeps what it asked for.
 * A new cache folder gets <root>/_defaults.conf as its ccache.conf, or a built-in default of 10G, and a project-path file naming
 * the project's main work tree (for the build queue's clean-up of caches whose project is gone).
 * The real ccache is $CCACHE_REAL, else /usr/bin/ccache, else /usr/local/bin/ccache.
 *
 * Cost: one getcwd and a stat per folder level up to the repository root, about 20 microseconds.
 * Build: gcc -O2 -static -o ccache ccache_project.c (see switch.sh).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* A path too long for a buffer just fails to match: the cache then falls back to "default". */
#pragma GCC diagnostic ignored "-Wformat-truncation"

#ifndef DEFAULT_ROOT
#define DEFAULT_ROOT "/mnt/109313D2109313D2/ccaches"
#endif
#ifndef DEFAULT_HOT_ROOT
#define DEFAULT_HOT_ROOT "" /* set with -DDEFAULT_HOT_ROOT='"/path"' (switch.sh --hot-tier) for the two-tier layout */
#endif
#define BUILTIN_CONF "compression = true\ncompression_level = 9\nmax_size = 10G\nhash_dir = false\n"

static const char *base_name(const char *p) {
	const char *s = strrchr(p, '/');
	return s ? s + 1 : p;
}

static void dir_name(char *p) {
	char *s = strrchr(p, '/');
	if (!s) {
		strcpy(p, ".");
	} else if (s == p) {
		p[1] = 0;
	} else {
		*s = 0;
	}
}

static int read_line(const char *path, char *out, size_t n) {
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		return -1;
	}
	ssize_t r = read(fd, out, n - 1);
	close(fd);
	if (r <= 0) {
		return -1;
	}
	out[r] = 0;
	char *nl = strpbrk(out, "\r\n");
	if (nl) {
		*nl = 0;
	}
	return 0;
}

/* Finds the git common directory for the current folder. Returns 0 and fills common. */
static int find_common_dir(char *common, size_t n) {
	char dir[PATH_MAX], p[PATH_MAX + 8], line[PATH_MAX + 16], gitdir[PATH_MAX + 32], cd[PATH_MAX + 32];
	struct stat st;
	if (!getcwd(dir, sizeof dir)) {
		return -1;
	}
	for (;;) {
		snprintf(p, sizeof p, "%s/.git", dir);
		if (lstat(p, &st) == 0) {
			if (S_ISDIR(st.st_mode)) {
				snprintf(common, n, "%s", p);
				return 0;
			}
			if (S_ISREG(st.st_mode) && read_line(p, line, sizeof line) == 0 && strncmp(line, "gitdir:", 7) == 0) {
				const char *g = line + 7;
				while (*g == ' ') {
					g++;
				}
				if (*g == '/') {
					snprintf(gitdir, sizeof gitdir, "%s", g);
				} else {
					snprintf(gitdir, sizeof gitdir, "%s/%s", dir, g);
				}
				snprintf(cd, sizeof cd, "%s/commondir", gitdir);
				char rel[PATH_MAX];
				char joined[PATH_MAX * 2 + 8];
				if (read_line(cd, rel, sizeof rel) == 0) {
					snprintf(joined, sizeof joined, "%s/%s", gitdir, rel);
				} else {
					snprintf(joined, sizeof joined, "%s", gitdir);
				}
				if (!realpath(joined, common)) {
					snprintf(common, n, "%s", joined);
				}
				return 0;
			}
		}
		if (strcmp(dir, "/") == 0) {
			return -1;
		}
		dir_name(dir);
	}
}

static void sanitize(char *s) {
	for (; *s; s++) {
		if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '.' || *s == '_' || *s == '-')) {
			*s = '_';
		}
	}
}

static void write_conf(const char *folder, const char *root) {
	char conf[PATH_MAX + 32], tmpl[PATH_MAX + 32], body[4096];
	snprintf(conf, sizeof conf, "%s/ccache.conf", folder);
	int fd = open(conf, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
	if (fd < 0) {
		return;
	}
	size_t len = 0;
	snprintf(tmpl, sizeof tmpl, "%s/_defaults.conf", root);
	int in = open(tmpl, O_RDONLY | O_CLOEXEC);
	if (in >= 0) {
		ssize_t r = read(in, body, sizeof body);
		close(in);
		if (r > 0) {
			len = (size_t)r;
		}
	}
	if (len == 0) {
		len = strlen(BUILTIN_CONF);
		memcpy(body, BUILTIN_CONF, len);
	}
	if (write(fd, body, len) < 0) {
		/* Nothing to do: the cache still works with ccache's defaults. */
	}
	close(fd);
}

/* <folder>/project-path holds the project's main work tree, one line, so the build queue's daily chore can drop the cache of a
 * project that no longer exists. Written once (O_EXCL); a failed open costs one syscall per compile. */
static void write_project_path(const char *folder, const char *top) {
	char file[PATH_MAX + 32];
	snprintf(file, sizeof file, "%s/project-path", folder);
	int fd = open(file, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
	if (fd < 0) {
		return;
	}
	char line[PATH_MAX + 2];
	int len = snprintf(line, sizeof line, "%s\n", top);
	if (len > 0 && write(fd, line, (size_t)len) < 0) {
		/* Nothing to do: the chore then waits for the entries to go unused. */
	}
	close(fd);
}

int main(int argc, char **argv) {
	(void)argc;
	const char *real = getenv("CCACHE_REAL");
	if (!real || !*real) {
		real = access("/usr/bin/ccache", X_OK) == 0 ? "/usr/bin/ccache" : "/usr/local/bin/ccache";
	}
	const char *root = getenv("CCACHE_PROJECTS_ROOT");
	if (!root || !*root) {
		root = DEFAULT_ROOT;
	}
	struct stat st;
	if (!getenv("CCACHE_DIR") && !getenv("CCACHE_CONFIGPATH") && stat(root, &st) == 0 && S_ISDIR(st.st_mode)) {
		char name[NAME_MAX + 1] = "default", common[PATH_MAX], top[PATH_MAX] = "", parent[PATH_MAX];
		const char *forced = getenv("CCACHE_PROJECT");
		int have_top = 0;
		if (find_common_dir(common, sizeof common) == 0) {
			char *mod = strstr(common, "/.git/modules/");
			if (mod) {
				/* A submodule: its project is the super project. */
				*mod = 0;
				snprintf(top, sizeof top, "%s", common);
				have_top = 1;
			} else if (strcmp(base_name(common), ".git") == 0) {
				snprintf(top, sizeof top, "%s", common);
				dir_name(top);
				have_top = 1;
			} else {
				snprintf(name, sizeof name, "%s", base_name(common));
				size_t l = strlen(name);
				if (l > 4 && strcmp(name + l - 4, ".git") == 0) {
					name[l - 4] = 0;
				}
				snprintf(top, sizeof top, "%s", common);
			}
			if (have_top) {
				snprintf(name, sizeof name, "%s", base_name(top));
			}
			if (!getenv("CCACHE_BASEDIR")) {
				snprintf(parent, sizeof parent, "%s", top);
				dir_name(parent);
				if (strcmp(parent, "/") != 0) {
					setenv("CCACHE_BASEDIR", parent, 0);
				}
			}
		}
		if (forced && *forced) {
			snprintf(name, sizeof name, "%s", forced);
		}
		sanitize(name);
		if (!*name || strcmp(name, ".") == 0 || strcmp(name, "..") == 0 || name[0] == '_') {
			snprintf(name, sizeof name, "default");
		}
		char folder[PATH_MAX + NAME_MAX + 2], secondary[PATH_MAX + NAME_MAX + 2], url[PATH_MAX + NAME_MAX + 40];
		const char *hot = getenv("CCACHE_HOT_ROOT");
		if (!hot) {
			hot = DEFAULT_HOT_ROOT;
		}
		if (*hot && stat(hot, &st) == 0 && S_ISDIR(st.st_mode)) {
			snprintf(folder, sizeof folder, "%s/%s", hot, name);
			snprintf(secondary, sizeof secondary, "%s/%s", root, name);
			mkdir(secondary, 0755);
			/* update-mtime: a hit touches the entry, so switch.sh trim can drop what nothing has used for N days. */
			snprintf(url, sizeof url, "file:%s|update-mtime=true", secondary);
			setenv("CCACHE_SECONDARY_STORAGE", url, 0);
		} else {
			snprintf(folder, sizeof folder, "%s/%s", root, name);
		}
		if (mkdir(folder, 0755) == 0) {
			write_conf(folder, root);
		} else if (errno != EEXIST) {
			execv(real, argv); /* Cannot make the folder: use ccache's own config. */
		}
		if (*top && !(forced && *forced)) {
			write_project_path(folder, top);
		}
		setenv("CCACHE_DIR", folder, 1);
	}
	execv(real, argv);
	perror("ccache_project: cannot run the real ccache");
	return 127;
}

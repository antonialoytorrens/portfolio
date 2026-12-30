#include "util.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

enum { MAXLANG = 16 };

typedef struct {
	char *author;
	char *base;
	char *langs_raw;
	char *srclang;
	char *year;
	char *content;
	char *i18n;
	char *templates;
	char *public_dir;
	char *work;
	char *sblg;
	char *lowdown;
	char *mkart;
	char *serve_host;
	char *serve_port;
	char *remote_user;
	char *remote_host;
	char *remote_path;
	char *rsync_opts;
	char *langv[MAXLANG];
	int nlang;
} cfg;

static cfg C;

typedef struct {
	char *lang;
	kvmap *map;
} cached;

static cached cache[MAXLANG];
static int ncache;

static char *env_or(const char *key, const char *def)
{
	const char *v = getenv(key);
	char *copy;

	if (!v || !v[0])
		v = def;
	copy = strdup(v);
	if (!copy)
		die("oom");
	return copy;
}

static void pathf(char *dst, size_t n, const char *fmt, ...)
{
	va_list ap;
	int k;

	va_start(ap, fmt);
	k = vsnprintf(dst, n, fmt, ap);
	va_end(ap);
	if (k < 0 || (size_t)k >= n)
		die("path too long");
}

static void load_cfg(void)
{
	char ybuf[16];
	char *owned;
	char *tok;
	char *save = NULL;
	const char *year_env = getenv("YEAR");

	memset(&C, 0, sizeof C);
	C.author = env_or("AUTHOR", "Antoni Aloy Torrens");
	C.base = env_or("BASE_DOMAIN", "https://antonialoytorrens.com");
	C.langs_raw = env_or("LANGS", "ca es en");
	C.srclang = env_or("SRCLANG", "ca");
	C.content = env_or("CONTENT_DIR", "content");
	C.i18n = env_or("I18N_DIR", "i18n");
	C.templates = env_or("TEMPLATE_DIR", "templates");
	C.public_dir = env_or("PUBLIC_DIR", "public");
	C.work = env_or("WORK_DIR", ".work");
	C.sblg = env_or("SBLG", "sblg");
	C.lowdown = env_or("LOWDOWN", "lowdown --html-no-skiphtml --html-no-escapehtml");
	C.mkart = env_or("MKART", "bin/mkarticle");
	C.serve_host = env_or("SERVE_HOST", "127.0.0.1");
	C.serve_port = env_or("SERVE_PORT", "8080");
	C.remote_user = env_or("REMOTE_USER", "user");
	C.remote_host = env_or("REMOTE_HOST", "example.com");
	C.remote_path = env_or("REMOTE_PATH", "/var/www/html");
	C.rsync_opts = env_or("RSYNC_OPTS", "-avz --delete");
	if (year_env && year_env[0])
		C.year = strdup(year_env);
	else {
		int y = year_from_time(time(NULL));

		if (y < 0)
			die("gmtime");
		snprintf(ybuf, sizeof ybuf, "%d", y);
		C.year = strdup(ybuf);
	}
	if (!C.year)
		die("oom");
	owned = strdup(C.langs_raw);
	if (!owned)
		die("oom");
	for (save = NULL, tok = strtok_r(owned, " \t", &save); tok;
		tok = strtok_r(NULL, " \t", &save)) {
		if (C.nlang == MAXLANG)
			die("too many languages");
		C.langv[C.nlang++] = strdup(tok);
	}
	free(owned);
}

static int lang_ok(const char *lang)
{
	int i;

	for (i = 0; i < C.nlang; i++) {
		if (strcmp(C.langv[i], lang) == 0)
			return 1;
	}
	return 0;
}

static kvmap *lang_map(const char *lang)
{
	char path[PATH_MAX];
	char *text;
	kvmap *m = NULL;
	int i;

	for (i = 0; i < ncache; i++) {
		if (strcmp(cache[i].lang, lang) == 0)
			return cache[i].map;
	}
	if (ncache == MAXLANG)
		die("too many languages");
	pathf(path, sizeof path, "%s/%s.json", C.i18n, lang);
	text = read_file(path, NULL);
	if (!text)
		die("read %s: %s", path, strerror(errno));
	if (json_load_mem(text, &m) != 0)
		die("json %s", path);
	free(text);
	cache[ncache].lang = strdup(lang);
	cache[ncache].map = m;
	ncache++;
	return m;
}

static const char *need(kvmap *m, const char *key)
{
	const char *v = kv_get(m, key);

	if (!v)
		die("missing key %s", key);
	return v;
}

static char *must_read(const char *path)
{
	char *text = read_file(path, NULL);

	if (!text)
		die("read %s: %s", path, strerror(errno));
	return text;
}

static void must_write(const char *path, const void *data, size_t len)
{
	if (write_file(path, data, len) != 0)
		die("write %s: %s", path, strerror(errno));
}

static void must_mkdir(const char *path)
{
	if (mkdir_p(path) != 0)
		die("mkdir %s: %s", path, strerror(errno));
}

static strvec *list_md(const char *dir)
{
	DIR *d = opendir(dir);
	const struct dirent *de;
	strvec *v;

	if (!d)
		return NULL;
	v = strvec_new();
	while ((de = readdir(d))) {
		size_t n = strlen(de->d_name);

		if (n > 3 && strcmp(de->d_name + n - 3, ".md") == 0)
			strvec_push(v, de->d_name);
	}
	closedir(d);
	strvec_sort(v);
	return v;
}

static void stem(const char *fn, char *out, size_t n)
{
	size_t len = strlen(fn);

	if (len > 3 && strcmp(fn + len - 3, ".md") == 0)
		len -= 3;
	if (len >= n)
		die("name too long");
	memcpy(out, fn, len);
	out[len] = 0;
}

static void pagesrc(const char *lang, const char *name, char *out, size_t n)
{
	pathf(out, n, "%s/%s/%s.md", C.content, lang, name);
	if (access(out, R_OK) == 0)
		return;
	pathf(out, n, "%s/%s/%s.md", C.content, C.srclang, name);
}

static void selfurls(kvmap *page, const char *name)
{
	int i;

	for (i = 0; i < C.nlang; i++) {
		const char *x = C.langv[i];
		char key[64];
		char val[PATH_MAX];
		const char *slug = NULL;

		if (name) {
			char sk[64];

			snprintf(sk, sizeof sk, "slug.%s", name);
			slug = need(lang_map(x), sk);
			pathf(val, sizeof val, "/%s/%s/", x, slug);
		} else
			pathf(val, sizeof val, "/%s/", x);
		snprintf(key, sizeof key, "url.self.%s", x);
		if (kv_put(page, key, val) != 0)
			die("oom");
	}
}

static void selfurls_post(kvmap *page, const char *stemname)
{
	int i;

	for (i = 0; i < C.nlang; i++) {
		const char *x = C.langv[i];
		char key[64];
		char val[PATH_MAX];
		const char *slug = need(lang_map(x), "slug.blog");

		pathf(val, sizeof val, "/%s/%s/post/%s.html", x, slug, stemname);
		snprintf(key, sizeof key, "url.self.%s", x);
		if (kv_put(page, key, val) != 0)
			die("oom");
	}
}

static char *concat(const char *a, const char *b)
{
	size_t na = strlen(a);
	size_t nb = strlen(b);
	char *out = malloc(na + nb + 1);

	if (!out)
		die("oom");
	memcpy(out, a, na);
	memcpy(out + na, b, nb);
	out[na + nb] = 0;
	return out;
}

static kvmap *page_new(const char *section, const char *heading,
	const char *title, const char *desc, const char *name)
{
	kvmap *page;

	if (kv_new(&page) != 0)
		die("oom");
	if (kv_put(page, "section", section) != 0 ||
		kv_put(page, "page_heading", heading) != 0 ||
		kv_put(page, "page_title", title) != 0 ||
		kv_put(page, "page_description", desc) != 0)
		die("oom");
	selfurls(page, name);
	return page;
}

static void sblg_run(char **flags, size_t nflags, const char *out,
	const char *tmpl, char **files, size_t nfiles)
{
	strvec *av = strvec_new();
	size_t i;

	strvec_push(av, C.sblg);
	for (i = 0; i < nflags; i++)
		strvec_push(av, flags[i]);
	strvec_push(av, "-o");
	strvec_push(av, out);
	strvec_push(av, "-t");
	strvec_push(av, tmpl);
	for (i = 0; i < nfiles; i++)
		strvec_push(av, files[i]);
	if (strvec_spawn(av) != 0)
		die("sblg %s", out);
	strvec_free(av);
}

static char *html_lang_slot(char *html)
{
	const char *from = "lang=\"en\"";
	const char *to = "lang=\"@@lang@@\"";
	const char *hit = strstr(html, from);
	char *out;
	size_t pre;
	size_t n;

	if (!hit)
		return html;
	pre = (size_t)(hit - html);
	n = strlen(html) + strlen(to) - strlen(from);
	out = malloc(n + 1);
	if (!out)
		die("oom");
	memcpy(out, html, pre);
	memcpy(out + pre, to, strlen(to));
	memcpy(out + pre + strlen(to), hit + strlen(from), strlen(hit + strlen(from)) + 1);
	free(html);
	return out;
}

static char *assemble(const char *tpl)
{
	char head[PATH_MAX];
	char mid[PATH_MAX];
	char foot[PATH_MAX];
	char *a;
	char *b;
	char *c;
	char *ab;
	char *out;

	pathf(head, sizeof head, "%s/partials/head.html", C.templates);
	pathf(mid, sizeof mid, "%s/%s.html", C.templates, tpl);
	pathf(foot, sizeof foot, "%s/partials/foot.html", C.templates);
	a = html_lang_slot(must_read(head));
	b = must_read(mid);
	c = must_read(foot);
	ab = concat(a, b);
	free(a);
	free(b);
	out = concat(ab, c);
	free(ab);
	free(c);
	return out;
}

static void linkify_file(const char *path, const char *lang, const char *slug)
{
	char *in = must_read(path);
	char *out = NULL;
	char tmp[PATH_MAX];

	drop_empty_nav(in);
	if (linkify(in, lang, slug, &out) != 0)
		die("linkify %s", path);
	pathf(tmp, sizeof tmp, "%s.tmp", path);
	must_write(tmp, out, strlen(out));
	if (rename(tmp, path) != 0)
		die("rename %s: %s", path, strerror(errno));
	free(in);
	free(out);
}

static kvmap *publish_map(const char *lang, kvmap *page)
{
	kvmap *map = NULL;

	if (kv_new(&map) != 0)
		die("oom");
	if (kv_merge(map, lang_map(lang)) != 0)
		die("oom");
	if (kv_put(map, "lang", lang) != 0 || kv_put(map, "author", C.author) != 0 ||
		kv_put(map, "year", C.year) != 0)
		die("oom");
	/* Values for aria-current in the language switcher. */
	for (int i = 0; i < C.nlang; i++) {
		char key[64];

		snprintf(key, sizeof key, "current.%s", C.langv[i]);
		if (kv_put(map, key, strcmp(C.langv[i], lang) == 0 ? "page" : "false") != 0)
			die("oom");
	}
	if (kv_merge(map, page) != 0)
		die("oom");
	return map;
}

static void publish(const char *lang, const char *blogslug, const char *tpl,
	const char *work, const char *out, int dolink,
	char **flags, size_t nflags, char **files, size_t nfiles,
	const inject_item *inj, size_t ninj, kvmap *page)
{
	kvmap *map = publish_map(lang, page);
	char *raw;
	char *step;
	char *baked = NULL;

	raw = assemble(tpl);
	if (ninj) {
		if (inject_apply(raw, inj, ninj, &step) != 0)
			die("inject %s", tpl);
		free(raw);
	} else
		step = raw;
	if (subst_apply(step, map, &baked) != 0)
		die("subst %s", tpl);
	free(step);
	must_write(work, baked, strlen(baked));
	free(baked);

	sblg_run(flags, nflags, out, work, files, nfiles);
	kv_free(map);
	if (dolink)
		linkify_file(out, lang, blogslug);
}

static void run_mk(char **argv)
{
	if (spawn_wait(argv) != 0)
		die("mkarticle %s", argv[1]);
}

/* Markdown files of content/<lang>/<sub>, or of the source language if none. */
static strvec *load_dir(const char *lang, const char *sub, char *dir, size_t n)
{
	strvec *list;

	pathf(dir, n, "%s/%s/%s", C.content, lang, sub);
	list = list_md(dir);
	if (list && strvec_len(list) > 0)
		return list;
	strvec_free(list);
	pathf(dir, n, "%s/%s/%s", C.content, C.srclang, sub);
	list = list_md(dir);
	if (!list)
		return strvec_new();
	return list;
}

static void render_posts(const char *lang, const char *blogdir, const char *sb,
	const strvec *posts, strvec *frags)
{
	size_t i;

	for (i = 0; i < strvec_len(posts); i++) {
		char base[256];
		char xml[PATH_MAX];
		char source[PATH_MAX];
		char md[PATH_MAX];
		char *args[9];

		stem(strvec_get(posts, i), base, sizeof base);
		pathf(md, sizeof md, "%s/%s", blogdir, strvec_get(posts, i));
		pathf(xml, sizeof xml, "%s/%s/blog/%s.xml", C.work, lang, base);
		pathf(source, sizeof source, "%s/post/%s.html", sb, base);
		args[0] = C.mkart;
		args[1] = md;
		args[2] = "--source";
		args[3] = source;
		args[4] = "--lang";
		args[5] = (char *)lang;
		args[6] = "-o";
		args[7] = xml;
		args[8] = NULL;
		run_mk(args);
		strvec_push(frags, xml);
	}
}

static char **frag_files(const strvec *frags, size_t *nfiles)
{
	char **files;
	size_t i;

	*nfiles = strvec_len(frags);
	files = *nfiles ? malloc(*nfiles * sizeof *files) : NULL;
	for (i = 0; i < *nfiles; i++)
		files[i] = strvec_get(frags, i);
	return files;
}

static void build_home(const char *lang, const char *sb, const char *item,
	char **files, size_t nfiles)
{
	char src[PATH_MAX];
	char intro[PATH_MAX];
	char *html = NULL;
	size_t hlen = 0;
	kvmap *jm = lang_map(lang);
	const char *th;
	kvmap *page;
	inject_item inj[2];
	char work[PATH_MAX];
	char out[PATH_MAX];

	pagesrc(lang, "index", src, sizeof src);
	pathf(intro, sizeof intro, "%s/%s/intro.html", C.work, lang);
	if (run_cmd(C.lowdown, src, &html, &hlen) != 0)
		die("lowdown %s", src);
	must_write(intro, html, hlen);
	free(html);
	th = need(jm, "title.home");
	page = page_new("about", th, th, need(jm, "desc.home"), NULL);
	inj[0].key = "home_intro";
	inj[0].path = intro;
	inj[1].key = "post_item";
	inj[1].path = item;
	pathf(work, sizeof work, "%s/%s/tmpl-index.html", C.work, lang);
	pathf(out, sizeof out, "%s/%s/index.html", C.public_dir, lang);
	publish(lang, sb, "index", work, out, 1, NULL, 0, files, nfiles, inj, 2, page);
	kv_free(page);
}

/* One XML fragment per Markdown file in content/<lang>/<name>/. */
static void render_items(const char *lang, const char *name, strvec *frags)
{
	char srcdir[PATH_MAX];
	char dir[PATH_MAX];
	strvec *list = load_dir(lang, name, srcdir, sizeof srcdir);
	size_t i;

	if (!strvec_len(list))
		die("no content in %s", srcdir);
	pathf(dir, sizeof dir, "%s/%s/%s", C.work, lang, name);
	must_mkdir(dir);
	for (i = 0; i < strvec_len(list); i++) {
		char base[256];
		char md[PATH_MAX];
		char xml[PATH_MAX];
		char *args[8];

		stem(strvec_get(list, i), base, sizeof base);
		pathf(md, sizeof md, "%s/%s", srcdir, strvec_get(list, i));
		pathf(xml, sizeof xml, "%s/%s.xml", dir, base);
		args[0] = C.mkart;
		args[1] = md;
		args[2] = "--item";
		args[3] = "--lang";
		args[4] = (char *)lang;
		args[5] = "-o";
		args[6] = xml;
		args[7] = NULL;
		run_mk(args);
		strvec_push(frags, xml);
	}
	strvec_free(list);
}

static void build_projects(const char *lang, const char *sb, const char *sp)
{
	char dir[PATH_MAX];
	char item[PATH_MAX];
	char work[PATH_MAX];
	char out[PATH_MAX];
	kvmap *jm = lang_map(lang);
	strvec *frags = strvec_new();
	const char *tt;
	char **files;
	size_t nfiles;
	inject_item inj[1];
	kvmap *page;

	pathf(dir, sizeof dir, "%s/%s/%s", C.public_dir, lang, sp);
	must_mkdir(dir);
	render_items(lang, "projects", frags);
	files = frag_files(frags, &nfiles);
	tt = need(jm, "title.projects");
	page = page_new("projects", tt, tt, need(jm, "desc.projects"), "projects");
	pathf(item, sizeof item, "%s/partials/item-projects.html", C.templates);
	inj[0].key = "item";
	inj[0].path = item;
	pathf(work, sizeof work, "%s/%s/tmpl-projects.html", C.work, lang);
	pathf(out, sizeof out, "%s/index.html", dir);
	publish(lang, sb, "projects", work, out, 0, NULL, 0, files, nfiles, inj, 1, page);
	kv_free(page);
	free(files);
	strvec_free(frags);
}

/* content/<lang>/cv.md inside templates/cv.html. */
static void build_cv(const char *lang, const char *sb, const char *sc)
{
	char dir[PATH_MAX];
	char md[PATH_MAX];
	char xml[PATH_MAX];
	char work[PATH_MAX];
	char out[PATH_MAX];
	kvmap *jm = lang_map(lang);
	char *args[7];
	char *one[1];
	char *cflag[1];
	const char *tt;
	kvmap *page;

	pathf(dir, sizeof dir, "%s/%s/%s", C.public_dir, lang, sc);
	must_mkdir(dir);
	pagesrc(lang, "cv", md, sizeof md);
	pathf(xml, sizeof xml, "%s/%s/page-cv.xml", C.work, lang);
	args[0] = C.mkart;
	args[1] = md;
	args[2] = "--lang";
	args[3] = (char *)lang;
	args[4] = "-o";
	args[5] = xml;
	args[6] = NULL;
	run_mk(args);
	tt = need(jm, "title.cv");
	page = page_new("cv", tt, tt, need(jm, "desc.cv"), "cv");
	one[0] = xml;
	cflag[0] = "-c";
	pathf(work, sizeof work, "%s/%s/tmpl-cv.html", C.work, lang);
	pathf(out, sizeof out, "%s/index.html", dir);
	publish(lang, sb, "cv", work, out, 0, cflag, 1, one, 1, NULL, 0, page);
	kv_free(page);
}

static void build_blog_index(const char *lang, const char *sb, const char *item,
	char **files, size_t nfiles)
{
	char dir[PATH_MAX];
	kvmap *jm = lang_map(lang);
	const char *tb = need(jm, "title.blog");
	kvmap *page;
	inject_item inj[1];
	char work[PATH_MAX];
	char out[PATH_MAX];

	pathf(dir, sizeof dir, "%s/%s/%s", C.public_dir, lang, sb);
	must_mkdir(dir);
	page = page_new("blog", tb, tb, need(jm, "desc.blog"), "blog");
	inj[0].key = "post_item";
	inj[0].path = item;
	pathf(work, sizeof work, "%s/%s/tmpl-blog.html", C.work, lang);
	pathf(out, sizeof out, "%s/index.html", dir);
	publish(lang, sb, "blog", work, out, 1, NULL, 0, files, nfiles, inj, 1, page);
	kv_free(page);
}

static void stem_xml(const char *frag, char *stemname, size_t n)
{
	const char *base = strrchr(frag, '/');
	size_t bl;

	base = base ? base + 1 : frag;
	bl = strlen(base);
	if (bl > 4 && strcmp(base + bl - 4, ".xml") == 0)
		bl -= 4;
	if (bl >= n)
		die("name too long");
	memcpy(stemname, base, bl);
	stemname[bl] = 0;
}

/* title.<stem> of every post, from the opening tag that mkarticle wrote. */
static kvmap *post_titles(char **files, size_t nfiles)
{
	static const char attr[] = " data-sblg-title=\"";
	kvmap *titles = NULL;
	size_t i;

	if (kv_new(&titles) != 0)
		die("oom");
	for (i = 0; i < nfiles; i++) {
		char stemname[256];
		char key[300];
		char *xml = must_read(files[i]);
		char *title;

		stem_xml(files[i], stemname, sizeof stemname);
		pathf(key, sizeof key, "title.%s", stemname);
		xml[strcspn(xml, "\n")] = 0;
		title = strstr(xml, attr);
		if (title) {
			title += sizeof attr - 1;
			title[strcspn(title, "\"")] = 0;
		}
		/* A post without a title is listed by its file name. */
		if (kv_put(titles, key, title && *title ? title : stemname) != 0)
			die("oom");
		free(xml);
	}
	return titles;
}

static void build_post_pages(const char *lang, const char *sb, char **files, size_t nfiles)
{
	char dir[PATH_MAX];
	size_t i;
	char *cflag[2];
	kvmap *titles = post_titles(files, nfiles);

	pathf(dir, sizeof dir, "%s/%s/%s/post", C.public_dir, lang, sb);
	must_mkdir(dir);
	/* -C: show one post, but read them all to know its neighbours. */
	cflag[0] = "-C";
	for (i = 0; i < nfiles; i++) {
		char stemname[256];
		char source[PATH_MAX];
		char work[PATH_MAX];
		char out[PATH_MAX];
		kvmap *page;
		char *html;
		char *filled;

		stem_xml(files[i], stemname, sizeof stemname);
		page = page_new("blog", "${sblg-title}", "${sblg-titletext}",
			"${sblg-aside}", "blog");
		selfurls_post(page, stemname);
		/* sblg knows each post by the --source that render_posts gave it. */
		pathf(source, sizeof source, "%s/post/%s.html", sb, stemname);
		cflag[1] = source;
		pathf(work, sizeof work, "%s/%s/tmpl-post.html", C.work, lang);
		pathf(out, sizeof out, "%s/%s.html", dir, stemname);
		publish(lang, sb, "post", work, out, 1, cflag, 2, files, nfiles, NULL, 0, page);
		kv_free(page);
		/* Only now does the page name its neighbours. */
		html = must_read(out);
		filled = fill_titles(html, titles);
		must_write(out, filled, strlen(filled));
		free(html);
		free(filled);
	}
	kv_free(titles);
}

static void publish_tag(const char *lang, const char *sb, const char *tb,
	const char *thead, const char *item, const char *tag,
	char **files, size_t nfiles)
{
	char title[512];
	char dir[PATH_MAX];
	kvmap *page;
	inject_item inj[1];
	char work[PATH_MAX];
	char out[PATH_MAX];

	snprintf(title, sizeof title, "%s %s", thead, tag);
	{
		kvmap *jm = lang_map(lang);
		char desc[512];

		snprintf(desc, sizeof desc, "%s %s.", need(jm, "desc.tag"), tag);
		page = page_new("blog", tb, title, desc, "blog");
	}
	if (kv_put(page, "tag", tag) != 0)
		die("oom");
	inj[0].key = "post_item";
	inj[0].path = item;
	pathf(dir, sizeof dir, "%s/%s/%s/tag", C.public_dir, lang, sb);
	pathf(work, sizeof work, "%s/%s/tmpl-tag-%s.html", C.work, lang, tag);
	pathf(out, sizeof out, "%s/%s.html", dir, tag);
	publish(lang, sb, "tag", work, out, 1, NULL, 0, files, nfiles, inj, 1, page);
	kv_free(page);
}

static void build_tag_pages(const char *lang, const char *sb, const char *item,
	char **files, size_t nfiles)
{
	char dir[PATH_MAX];
	kvmap *jm = lang_map(lang);
	const char *tb = need(jm, "title.blog");
	const char *thead = need(jm, "tag.heading");
	strvec *av;
	char *listed = NULL;
	strvec *tags = NULL;
	size_t i;
	size_t t;

	pathf(dir, sizeof dir, "%s/%s/%s/tag", C.public_dir, lang, sb);
	must_mkdir(dir);
	if (!nfiles)
		return;
	av = strvec_new();
	strvec_push(av, C.sblg);
	strvec_push(av, "-l");
	for (i = 0; i < nfiles; i++)
		strvec_push(av, files[i]);
	if (strvec_capture(av, &listed, NULL) != 0)
		die("sblg -l");
	strvec_free(av);
	if (tags_collect(listed, &tags) != 0)
		die("tags");
	free(listed);
	for (t = 0; t < strvec_len(tags); t++)
		publish_tag(lang, sb, tb, thead, item, strvec_get(tags, t), files, nfiles);
	strvec_free(tags);
}

static void build_atom(const char *lang, kvmap *jm, char **files, size_t nfiles)
{
	char atom_in[PATH_MAX];
	char atom_tmpl[PATH_MAX];
	char atom_out[PATH_MAX];
	char *raw;
	char *baked = NULL;
	char *aflag[1];
	kvmap *page;

	pathf(atom_in, sizeof atom_in, "%s/atom.in.xml", C.templates);
	raw = must_read(atom_in);
	if (kv_new(&page) != 0)
		die("oom");
	if (kv_merge(page, jm) != 0)
		die("oom");
	if (kv_put(page, "lang", lang) != 0 || kv_put(page, "author", C.author) != 0 ||
		kv_put(page, "year", C.year) != 0 || kv_put(page, "base_url", C.base) != 0)
		die("oom");
	if (subst_apply(raw, page, &baked) != 0)
		die("subst atom");
	free(raw);
	kv_free(page);
	pathf(atom_tmpl, sizeof atom_tmpl, "%s/%s/atom-tmpl.xml", C.work, lang);
	must_write(atom_tmpl, baked, strlen(baked));
	free(baked);
	pathf(atom_out, sizeof atom_out, "%s/%s/atom.xml", C.public_dir, lang);
	aflag[0] = "-a";
	sblg_run(aflag, 1, atom_out, atom_tmpl, files, nfiles);
}

static void build_one(const char *lang)
{
	kvmap *jm;
	const char *sb;
	const char *sp;
	const char *sc;
	char dir[PATH_MAX];
	char blogdir[PATH_MAX];
	strvec *posts;
	strvec *frags;
	char **files;
	size_t nfiles;
	char item[PATH_MAX];

	if (!lang_ok(lang))
		die("usage: make build-one LANG=ca|es|en");
	jm = lang_map(lang);
	sb = need(jm, "slug.blog");
	sp = need(jm, "slug.projects");
	sc = need(jm, "slug.cv");
	printf("==> Building language '%s'\n", lang);

	pathf(dir, sizeof dir, "%s/%s/blog", C.work, lang);
	must_mkdir(dir);
	pathf(dir, sizeof dir, "%s/%s", C.public_dir, lang);
	must_mkdir(dir);

	posts = load_dir(lang, "blog", blogdir, sizeof blogdir);
	frags = strvec_new();
	render_posts(lang, blogdir, sb, posts, frags);
	files = frag_files(frags, &nfiles);
	pathf(item, sizeof item, "%s/partials/postitem.html", C.templates);
	build_home(lang, sb, item, files, nfiles);
	build_projects(lang, sb, sp);
	build_cv(lang, sb, sc);
	build_blog_index(lang, sb, item, files, nfiles);
	build_post_pages(lang, sb, files, nfiles);
	build_tag_pages(lang, sb, item, files, nfiles);
	build_atom(lang, jm, files, nfiles);

	free(files);
	strvec_free(frags);
	strvec_free(posts);
	printf("    language '%s' done.\n", lang);
}

static void assets(void)
{
	char dest[PATH_MAX];
	char reset[PATH_MAX];
	char theme[PATH_MAX];
	char styles[PATH_MAX];
	char bundle[PATH_MAX];
	char vendor[PATH_MAX];
	char *a;
	char *b;
	char *c;
	char *ab;
	char *joined;

	printf("==> Copying assets\n");
	must_mkdir(C.public_dir);
	pathf(dest, sizeof dest, "%s/assets", C.public_dir);
	if (rm_rf(dest) != 0)
		die("rm %s", dest);
	if (copy_tree("assets", dest) != 0)
		die("copy assets");
	pathf(reset, sizeof reset, "%s/css/vendor/reset.css", dest);
	pathf(theme, sizeof theme, "%s/css/theme.css", dest);
	pathf(styles, sizeof styles, "%s/css/styles.css", dest);
	pathf(bundle, sizeof bundle, "%s/css/bundle.css", dest);
	a = must_read(reset);
	b = must_read(theme);
	c = must_read(styles);
	ab = concat(a, b);
	joined = concat(ab, c);
	must_write(bundle, joined, strlen(joined));
	free(a);
	free(b);
	free(c);
	free(ab);
	free(joined);
	if (unlink(reset) != 0 || unlink(theme) != 0 || unlink(styles) != 0)
		die("unlink css");
	pathf(vendor, sizeof vendor, "%s/css/vendor", dest);
	rmdir(vendor);
}

static void all(void)
{
	pid_t pids[MAXLANG];
	int i;
	int bad = 0;

	assets();
	fflush(stdout);
	for (i = 0; i < C.nlang; i++) {
		pid_t pid = fork();

		if (pid < 0)
			die("fork: %s", strerror(errno));
		if (pid == 0) {
			build_one(C.langv[i]);
			fflush(stdout);
			fflush(stderr);
			PROFILE_FLUSH();
			_exit(0);
		}
		pids[i] = pid;
	}
	for (i = 0; i < C.nlang; i++) {
		int st;

		if (waitpid(pids[i], &st, 0) < 0)
			bad = 1;
		else if (!WIFEXITED(st) || WEXITSTATUS(st) != 0)
			bad = 1;
	}
	if (bad)
		exit(1);
	printf("Build complete -> %s/\n", C.public_dir);
}

static void clean(void)
{
	printf("==> Cleaning %s/ and %s/\n", C.public_dir, C.work);
	if (rm_rf(C.public_dir) != 0 || rm_rf(C.work) != 0)
		die("clean");
}

static void serve(void)
{
	char *av[9];

	all();
	printf("==> Serving %s/ at http://%s:%s/\n", C.public_dir, C.serve_host, C.serve_port);
	av[0] = "mini_httpd";
	av[1] = "-D";
	av[2] = "-h";
	av[3] = C.serve_host;
	av[4] = "-p";
	av[5] = C.serve_port;
	av[6] = "-d";
	av[7] = C.public_dir;
	av[8] = NULL;
	/* mini_httpd calls setsid() even with -D; forward Ctrl+C by pid. */
	if (spawn_wait_signals(av) != 0)
		die("mini_httpd");
}

static void sync_site(void)
{
	char src[PATH_MAX];
	char dest[PATH_MAX];
	strvec *av;
	char *buf;
	char *save = NULL;
	char *tok;

	all();
	printf("==> Syncing %s/ to %s@%s:%s\n", C.public_dir, C.remote_user, C.remote_host, C.remote_path);
	pathf(src, sizeof src, "%s/", C.public_dir);
	pathf(dest, sizeof dest, "%s@%s:%s", C.remote_user, C.remote_host, C.remote_path);
	av = strvec_new();
	strvec_push(av, "rsync");
	buf = strdup(C.rsync_opts);
	if (!buf)
		die("oom");
	for (tok = strtok_r(buf, " \t", &save); tok; tok = strtok_r(NULL, " \t", &save))
		strvec_push(av, tok);
	free(buf);
	strvec_push(av, src);
	strvec_push(av, dest);
	if (strvec_spawn(av) != 0)
		die("rsync");
	strvec_free(av);
}

static void help(void)
{
	printf("Targets: all (default), assets, build-one LANG=<lang>, clean, serve, rsync\n");
	printf("Languages: %s  (source/fallback: %s)\n", C.langs_raw, C.srclang);
}

int main(int argc, char **argv)
{
	const char *cmd = argc > 1 ? argv[1] : "all";

	load_cfg();
	if (strcmp(cmd, "all") == 0)
		all();
	else if (strcmp(cmd, "assets") == 0)
		assets();
	else if (strcmp(cmd, "build-one") == 0) {
		const char *lang = getenv("LANG");

		if (!lang)
			die("usage: make build-one LANG=ca|es|en");
		build_one(lang);
	} else if (strcmp(cmd, "clean") == 0)
		clean();
	else if (strcmp(cmd, "serve") == 0)
		serve();
	else if (strcmp(cmd, "rsync") == 0)
		sync_site();
	else if (strcmp(cmd, "help") == 0)
		help();
	else
		die("unknown target: %s", cmd);
	return 0;
}

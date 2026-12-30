#include "util.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void usage(void)
{
	die("usage: mkarticle <input.md> [-o out.xml] [--source path] [--lang ca|es|en] [--item]");
}

static int take_opt(const char *flag, int argc, char **argv, int *i, const char **dst)
{
	if (strcmp(argv[*i], flag) != 0 || *i + 1 >= argc)
		return 0;
	*dst = argv[++*i];
	return 1;
}

static void parse_args(int argc, char **argv, const char **src, const char **outpath,
	const char **source, const char **lang, int *item)
{
	int i;

	*src = NULL;
	*outpath = NULL;
	*source = NULL;
	*lang = NULL;
	*item = 0;
	for (i = 1; i < argc; i++) {
		if (take_opt("-o", argc, argv, &i, outpath))
			continue;
		if (take_opt("--source", argc, argv, &i, source))
			continue;
		if (take_opt("--lang", argc, argv, &i, lang))
			continue;
		if (strcmp(argv[i], "--item") == 0) {
			*item = 1;
			continue;
		}
		if (argv[i][0] == '-')
			usage();
		*src = argv[i];
	}
	if (!*src)
		usage();
}

static char *join_html(const char *pre, const char *html, size_t hlen, size_t *total)
{
	size_t plen = strlen(pre);
	const char *close = (strncmp(pre, "<div", 4) == 0) ? "</div>\n" : "</article>\n";
	size_t clen = strlen(close);
	char *doc;

	*total = plen + hlen + clen;
	doc = malloc(*total + 1);
	if (!doc)
		die("oom");
	memcpy(doc, pre, plen);
	memcpy(doc + plen, html, hlen);
	memcpy(doc + plen + hlen, close, clen + 1);
	return doc;
}

/*
 * Items are shown through sblg listings, where ${sblg-aside} is the only way to
 * get the body. Listings also print front matter values without re-escaping
 * them, so escape the ampersands in the prelude a second time.
 */
static char *item_prelude(const char *pre)
{
	static const char open[] = "<aside>\n";
	char *out = malloc(strlen(pre) * 5 + sizeof open);
	char *w = out;

	if (!out)
		die("oom");
	for (; *pre; pre++) {
		*w++ = *pre;
		if (*pre == '&') {
			memcpy(w, "amp;", 4);
			w += 4;
		}
	}
	memcpy(w, open, sizeof open);
	return out;
}

static char *wrap_body(char *html, size_t *hlen)
{
	static const char close[] = "</aside>\n";
	char *out = malloc(*hlen + sizeof close);

	if (!out)
		die("oom");
	memcpy(out, html, *hlen);
	memcpy(out + *hlen, close, sizeof close);
	*hlen += sizeof close - 1;
	free(html);
	return out;
}

/*
 * lowdown writes typographic punctuation as entities. NetSurf may wrap a line
 * in the middle of a word at one, so write the characters themselves. Works in
 * place: a UTF-8 character is always shorter than its entity.
 */
static void literal_punctuation(char *html, size_t *len)
{
	static const struct {
		const char *entity;
		const char *utf8;
	} map[] = {
		{ "&lsquo;", "\xe2\x80\x98" }, { "&#8216;", "\xe2\x80\x98" },
		{ "&rsquo;", "\xe2\x80\x99" }, { "&#8217;", "\xe2\x80\x99" },
		{ "&ldquo;", "\xe2\x80\x9c" }, { "&#8220;", "\xe2\x80\x9c" },
		{ "&rdquo;", "\xe2\x80\x9d" }, { "&#8221;", "\xe2\x80\x9d" },
		{ "&ndash;", "\xe2\x80\x93" }, { "&#8211;", "\xe2\x80\x93" },
		{ "&mdash;", "\xe2\x80\x94" }, { "&#8212;", "\xe2\x80\x94" },
		{ "&hellip;", "\xe2\x80\xa6" }, { "&#8230;", "\xe2\x80\xa6" },
	};
	size_t in = 0;
	size_t out = 0;

	while (in < *len) {
		size_t i;

		for (i = 0; i < sizeof map / sizeof map[0]; i++) {
			size_t n = strlen(map[i].entity);

			if (n <= *len - in && memcmp(html + in, map[i].entity, n) == 0) {
				memcpy(html + out, map[i].utf8, 3);
				out += 3;
				in += n;
				break;
			}
		}
		if (i == sizeof map / sizeof map[0])
			html[out++] = html[in++];
	}
	*len = out;
}

static char *render_doc(const char *src, const char *source, const char *lang, int item,
	size_t *total)
{
	size_t len = 0;
	char *text = read_file(src, &len);
	char *pre = NULL;
	size_t body = 0;
	char tmpl[] = "/tmp/mkarticleXXXXXX";
	int fd;
	const char *ld;
	char *html = NULL;
	size_t hlen = 0;
	int rc;
	char *doc;

	if (!text)
		die("read %s: %s", src, strerror(errno));
	if (article_prelude(text, len, source, lang, &pre, &body) != 0)
		die("article %s", src);
	fd = mkstemp(tmpl);
	if (fd < 0)
		die("mkstemp: %s", strerror(errno));
	if (write_full(fd, text + body, len - body) != 0)
		die("write body: %s", strerror(errno));
	if (close(fd) != 0)
		die("close body: %s", strerror(errno));
	ld = getenv("LOWDOWN");
	if (!ld || !ld[0])
		ld = "lowdown --html-no-skiphtml --html-no-escapehtml";
	rc = run_cmd(ld, tmpl, &html, &hlen);
	unlink(tmpl);
	if (rc != 0)
		die("lowdown %s", src);
	literal_punctuation(html, &hlen);
	if (item) {
		char *wrapped = item_prelude(pre);

		free(pre);
		pre = wrapped;
		html = wrap_body(html, &hlen);
	}
	doc = join_html(pre, html, hlen, total);
	free(text);
	free(pre);
	free(html);
	return doc;
}

static void emit_doc(const char *outpath, const char *doc, size_t total)
{
	if (outpath) {
		if (write_file(outpath, doc, total) != 0)
			die("write %s: %s", outpath, strerror(errno));
		return;
	}
	if (fwrite(doc, 1, total, stdout) != total)
		die("write stdout");
}

int main(int argc, char **argv)
{
	const char *src;
	const char *outpath;
	const char *source;
	const char *lang;
	char *doc;
	size_t total = 0;
	int item;

	parse_args(argc, argv, &src, &outpath, &source, &lang, &item);
	doc = render_doc(src, source, lang, item, &total);
	emit_doc(outpath, doc, total);
	free(doc);
	return 0;
}

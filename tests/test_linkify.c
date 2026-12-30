#include "unity.h"
#include "util.h"

#include <stdlib.h>

void setUp(void) {}
void tearDown(void) {}

static void test_link(void)
{
	char *out = NULL;
	const char *in = "pre <span class=\"sblg-tag\">web</span> <span class=\"sblg-tag\">css</span>";
	const char *expect =
		"pre <a href=\"/ca/blog/tag/web.html\" class=\"sblg-tag\">web</a>"
		" <a href=\"/ca/blog/tag/css.html\" class=\"sblg-tag\">css</a>";
	const char *adjacent =
		"<span class=\"sblg-tag\">web</span><span class=\"sblg-tag\">css</span>";
	const char *adjacent_expect =
		"<a href=\"/ca/blog/tag/web.html\" class=\"sblg-tag\">web</a>"
		" <a href=\"/ca/blog/tag/css.html\" class=\"sblg-tag\">css</a>";

	TEST_ASSERT_EQUAL_INT(0, linkify(in, "ca", "blog", &out));
	TEST_ASSERT_EQUAL_STRING(expect, out);
	free(out);
	TEST_ASSERT_EQUAL_INT(0, linkify(adjacent, "ca", "blog", &out));
	TEST_ASSERT_EQUAL_STRING(adjacent_expect, out);
	free(out);
}

static void test_edges(void)
{
	char *out = NULL;
	const char *raw = "<span class=\"sblg-tag\">w<b>b</span>";

	TEST_ASSERT_EQUAL_INT(-1, linkify(NULL, "ca", "blog", &out));
	TEST_ASSERT_EQUAL_INT(-1, linkify("a", NULL, "blog", &out));
	TEST_ASSERT_EQUAL_INT(-1, linkify("a", "ca", NULL, &out));
	TEST_ASSERT_EQUAL_INT(0, linkify("hello", "ca", "blog", &out));
	TEST_ASSERT_EQUAL_STRING("hello", out);
	free(out);
	TEST_ASSERT_EQUAL_INT(0, linkify("<span class=\"sblg-tag\">web", "ca", "blog", &out));
	TEST_ASSERT_EQUAL_STRING("<span class=\"sblg-tag\">web", out);
	free(out);
	TEST_ASSERT_EQUAL_INT(0, linkify(raw, "ca", "blog", &out));
	TEST_ASSERT_EQUAL_STRING(raw, out);
	free(out);
}

static void test_tags(void)
{
	strvec *tags = NULL;

	TEST_ASSERT_EQUAL_INT(0, tags_collect("a\tweb\nb\tweb\nc\tcss\nlonely\n\n", &tags));
	TEST_ASSERT_EQUAL_UINT(3, strvec_len(tags));
	TEST_ASSERT_EQUAL_STRING("css", strvec_get(tags, 0));
	TEST_ASSERT_EQUAL_STRING("lonely", strvec_get(tags, 1));
	TEST_ASSERT_EQUAL_STRING("web", strvec_get(tags, 2));
	strvec_free(tags);
	TEST_ASSERT_EQUAL_INT(0, tags_collect(NULL, &tags));
	TEST_ASSERT_EQUAL_UINT(0, strvec_len(tags));
	strvec_free(tags);
	TEST_ASSERT_EQUAL_INT(0, tags_collect("", &tags));
	TEST_ASSERT_EQUAL_UINT(0, strvec_len(tags));
	strvec_free(tags);
	TEST_ASSERT_EQUAL_INT(0, tags_collect("a\tweb\textra\r\n", &tags));
	TEST_ASSERT_EQUAL_UINT(1, strvec_len(tags));
	TEST_ASSERT_EQUAL_STRING("web", strvec_get(tags, 0));
	strvec_free(tags);
	TEST_ASSERT_EQUAL_INT(0, tags_collect("solo", &tags));
	TEST_ASSERT_EQUAL_UINT(1, strvec_len(tags));
	TEST_ASSERT_EQUAL_STRING("solo", strvec_get(tags, 0));
	strvec_free(tags);
	TEST_ASSERT_EQUAL_UINT(0, strvec_len(NULL));
	strvec_free(NULL);
}

static void test_drop_empty_nav(void)
{
	char html[] = "a<p class=\"post-nav \"><a>x</a></p>b"
		"<p class=\"post-nav sblg-next-has\"><a>y</a></p>";

	drop_empty_nav(html);
	TEST_ASSERT_EQUAL_STRING(
		"ab<p class=\"post-nav sblg-next-has\"><a>y</a></p>", html);
}

static void test_fill_titles(void)
{
	kvmap *titles = NULL;
	char *out;

	TEST_ASSERT_EQUAL_INT(0, kv_new(&titles));
	TEST_ASSERT_EQUAL_INT(0, kv_put(titles, "title.a", "A &amp; B"));
	out = fill_titles("@@ -1 @@@@title.a@@ @@title.z@@ @@", titles);
	TEST_ASSERT_EQUAL_STRING("@@ -1 @@A &amp; B @@title.z@@ @@", out);
	free(out);
	kv_free(titles);
}

int main(void)
{
	UNITY_BEGIN();
	RUN_TEST(test_link);
	RUN_TEST(test_edges);
	RUN_TEST(test_tags);
	RUN_TEST(test_drop_empty_nav);
	RUN_TEST(test_fill_titles);
	return UNITY_END();
}

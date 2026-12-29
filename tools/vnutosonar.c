#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "util.h"

#include <cjson/cJSON.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define VNU_JSON "build/report/vnu.json"
#define OUT_PATH "build/report/vnu-sonar-issues.json"
#define DEFAULT_FILE "templates/index.html"

static const char *PAGE_MARKERS[] = {
	"/educ", "/experi", "/project", "/proyect",
};

static int soft_mode;

static const char *blog_file(const char *path)
{
	if (strstr(path, "/post/"))
		return "templates/post.html";
	if (strstr(path, "/tag/"))
		return "templates/tag.html";
	return "templates/blog.html";
}

static int path_has_any(const char *path, const char *const *markers, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++) {
		if (strstr(path, markers[i]))
			return 1;
	}
	return 0;
}

static const char *file_for_path(const char *path)
{
	if (!path || !*path)
		return DEFAULT_FILE;
	if (strstr(path, "/blog/"))
		return blog_file(path);
	if (strstr(path, "/project") || strstr(path, "/proyect"))
		return "templates/projects.html";
	if (path_has_any(path, PAGE_MARKERS,
	    sizeof PAGE_MARKERS / sizeof PAGE_MARKERS[0]))
		return "templates/listing.html";
	return DEFAULT_FILE;
}

/* file:///abs/.../public/ca/index.html or public/ca/... -> public-relative */
static const char *strip_url(const char *url, char *buf, size_t n)
{
	const char *hit;

	if (!url || !*url) {
		buf[0] = '\0';
		return buf;
	}
	hit = strstr(url, "/public/");
	if (hit) {
		snprintf(buf, n, "%s", hit + 1);
		return buf;
	}
	if (strncmp(url, "public/", 7) == 0) {
		snprintf(buf, n, "%s", url);
		return buf;
	}
	snprintf(buf, n, "%s", url);
	return buf;
}

static cJSON *find_rule(cJSON *rules, const char *id)
{
	cJSON *it;

	cJSON_ArrayForEach(it, rules) {
		const cJSON *rid;

		rid = cJSON_GetObjectItemCaseSensitive(it, "id");
		if (cJSON_IsString(rid) && rid->valuestring
		    && strcmp(rid->valuestring, id) == 0)
			return it;
	}
	return NULL;
}

static int json_add_strings(cJSON *obj, const char *const (*fields)[2], size_t n)
{
	size_t i;

	for (i = 0; i < n; i++) {
		if (!cJSON_AddStringToObject(obj, fields[i][0], fields[i][1]))
			return -1;
	}
	return 0;
}

static const char *sev_for_type(const char *type)
{
	if (type && strcmp(type, "error") == 0)
		return "MAJOR";
	return "MINOR";
}

static const char *impact_sev(const char *type)
{
	if (type && strcmp(type, "error") == 0)
		return "HIGH";
	return "MEDIUM";
}

static int add_rule(cJSON *rules, const char *rule_id, const char *type)
{
	cJSON *rule;
	cJSON *impacts;
	cJSON *impact;
	const char *sev;
	const char *isev;
	const char *rule_fields[7][2];
	const char *impact_fields[2][2];

	if (find_rule(rules, rule_id))
		return 0;

	rule = cJSON_CreateObject();
	impacts = cJSON_CreateArray();
	impact = cJSON_CreateObject();
	if (!rule || !impacts || !impact) {
		cJSON_Delete(rule);
		cJSON_Delete(impacts);
		cJSON_Delete(impact);
		return -1;
	}
	sev = sev_for_type(type);
	isev = impact_sev(type);

	rule_fields[0][0] = "id";
	rule_fields[0][1] = rule_id;
	rule_fields[1][0] = "name";
	rule_fields[1][1] = "W3C Nu Html Checker";
	rule_fields[2][0] = "description";
	rule_fields[2][1] =
		"HTML conformance / accessibility markup issue (validator.w3.org/nu).";
	rule_fields[3][0] = "engineId";
	rule_fields[3][1] = "vnu";
	rule_fields[4][0] = "cleanCodeAttribute";
	rule_fields[4][1] = "CONVENTIONAL";
	rule_fields[5][0] = "type";
	rule_fields[5][1] = "CODE_SMELL";
	rule_fields[6][0] = "severity";
	rule_fields[6][1] = sev;
	impact_fields[0][0] = "softwareQuality";
	impact_fields[0][1] = "MAINTAINABILITY";
	impact_fields[1][0] = "severity";
	impact_fields[1][1] = isev;

	if (json_add_strings(rule, rule_fields, 7) != 0
	    || json_add_strings(impact, impact_fields, 2) != 0) {
		cJSON_Delete(rule);
		cJSON_Delete(impacts);
		cJSON_Delete(impact);
		return -1;
	}
	cJSON_AddItemToArray(impacts, impact);
	cJSON_AddItemToObject(rule, "impacts", impacts);
	cJSON_AddItemToArray(rules, rule);
	return 0;
}

static int add_issue(cJSON *issues, const char *rule_id, const char *msg,
	const char *file_path, int line)
{
	cJSON *issue;
	cJSON *loc;
	cJSON *range;
	int start = line > 0 ? line : 1;

	issue = cJSON_CreateObject();
	loc = cJSON_CreateObject();
	range = cJSON_CreateObject();
	if (!issue || !loc || !range) {
		cJSON_Delete(issue);
		cJSON_Delete(loc);
		cJSON_Delete(range);
		return -1;
	}
	if (!cJSON_AddStringToObject(issue, "ruleId", rule_id)
	    || !cJSON_AddNumberToObject(issue, "effortMinutes", 5)
	    || !cJSON_AddStringToObject(loc, "message", msg)
	    || !cJSON_AddStringToObject(loc, "filePath", file_path)
	    || !cJSON_AddNumberToObject(range, "startLine", start)) {
		cJSON_Delete(issue);
		cJSON_Delete(loc);
		cJSON_Delete(range);
		return -1;
	}
	cJSON_AddItemToObject(loc, "textRange", range);
	cJSON_AddItemToObject(issue, "primaryLocation", loc);
	cJSON_AddItemToArray(issues, issue);
	return 0;
}

static int write_payload(cJSON *rules, cJSON *issues)
{
	cJSON *root;
	char *printed;
	size_t len;
	int rc;
	FILE *fp;

	root = cJSON_CreateObject();
	if (!root)
		return -1;
	cJSON_AddItemToObject(root, "rules", rules);
	cJSON_AddItemToObject(root, "issues", issues);
	printed = cJSON_Print(root);
	cJSON_DetachItemFromObject(root, "rules");
	cJSON_DetachItemFromObject(root, "issues");
	cJSON_Delete(root);
	if (!printed)
		return -1;
	len = strlen(printed);
	if (mkdir_p("build/report") != 0) {
		free(printed);
		return -1;
	}
	rc = write_file(OUT_PATH, printed, len);
	free(printed);
	if (rc != 0)
		return rc;
	fp = fopen(OUT_PATH, "a");
	if (fp) {
		fputc('\n', fp);
		fclose(fp);
	}
	return 0;
}

static int process_message(cJSON *msg, cJSON *rules, cJSON *issues,
	int *nerrors, int *nwarnings, int *nissues)
{
	const cJSON *type_j;
	const cJSON *url_j;
	const cJSON *message_j;
	const cJSON *line_j;
	const char *type;
	const char *url;
	const char *text;
	const char *tmpl;
	char pathbuf[PATH_MAX];
	char rule_id[64];
	char outmsg[1024];
	int line = 1;
	int n;

	type_j = cJSON_GetObjectItemCaseSensitive(msg, "type");
	type = (cJSON_IsString(type_j) && type_j->valuestring)
		? type_j->valuestring : "info";
	if (strcmp(type, "non-document-error") == 0)
		type = "error";
	else if (strcmp(type, "info") == 0) {
		const cJSON *sub;

		/* vnu emits a11y hints as type=info + subType=warning */
		sub = cJSON_GetObjectItemCaseSensitive(msg, "subType");
		if (!cJSON_IsString(sub) || !sub->valuestring
		    || strcmp(sub->valuestring, "warning") != 0)
			return 0;
		type = "warning";
	}

	url_j = cJSON_GetObjectItemCaseSensitive(msg, "url");
	url = (cJSON_IsString(url_j) && url_j->valuestring)
		? url_j->valuestring : "";
	message_j = cJSON_GetObjectItemCaseSensitive(msg, "message");
	text = (cJSON_IsString(message_j) && message_j->valuestring)
		? message_j->valuestring : "(no message)";
	line_j = cJSON_GetObjectItemCaseSensitive(msg, "lastLine");
	if (!cJSON_IsNumber(line_j))
		line_j = cJSON_GetObjectItemCaseSensitive(msg, "firstLine");
	if (cJSON_IsNumber(line_j))
		line = line_j->valueint;

	strip_url(url, pathbuf, sizeof pathbuf);
	tmpl = file_for_path(pathbuf);

	n = snprintf(rule_id, sizeof rule_id, "vnu-%s", type);
	if (n < 0 || (size_t)n >= sizeof rule_id)
		return -1;
	if (add_rule(rules, rule_id, type) != 0)
		return -1;

	n = snprintf(outmsg, sizeof outmsg, "[%s] %s",
		pathbuf[0] ? pathbuf : "?", text);
	if (n < 0 || (size_t)n >= sizeof outmsg)
		return -1;
	if (add_issue(issues, rule_id, outmsg, tmpl, line) != 0)
		return -1;

	(*nissues)++;
	if (strcmp(type, "error") == 0)
		(*nerrors)++;
	else
		(*nwarnings)++;

	fprintf(stderr, "vnu %s:%d: %s: %s\n",
		pathbuf[0] ? pathbuf : "?", line, type, text);
	return 0;
}

int main(int argc, char **argv)
{
	char *text;
	cJSON *root;
	cJSON *messages;
	cJSON *msg;
	cJSON *rules;
	cJSON *issues;
	int nerrors = 0;
	int nwarnings = 0;
	int nissues = 0;
	int i;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--soft") == 0)
			soft_mode = 1;
		else {
			fprintf(stderr, "usage: %s [--soft]\n", argv[0]);
			return 2;
		}
	}

	rules = cJSON_CreateArray();
	issues = cJSON_CreateArray();
	if (!rules || !issues)
		die("oom");

	text = read_file(VNU_JSON, NULL);
	if (!text) {
		fprintf(stderr, "vnutosonar: missing %s\n", VNU_JSON);
		if (write_payload(rules, issues) != 0) {
			cJSON_Delete(rules);
			cJSON_Delete(issues);
			die("vnutosonar: write empty");
		}
		cJSON_Delete(rules);
		cJSON_Delete(issues);
		return soft_mode ? 0 : 1;
	}

	root = cJSON_Parse(text);
	free(text);
	if (!root) {
		cJSON_Delete(rules);
		cJSON_Delete(issues);
		die("vnutosonar: parse %s", VNU_JSON);
	}

	messages = cJSON_GetObjectItemCaseSensitive(root, "messages");
	if (!cJSON_IsArray(messages)) {
		cJSON_Delete(root);
		cJSON_Delete(rules);
		cJSON_Delete(issues);
		die("vnutosonar: no messages array");
	}

	cJSON_ArrayForEach(msg, messages) {
		if (process_message(msg, rules, issues, &nerrors, &nwarnings,
		    &nissues) != 0) {
			cJSON_Delete(root);
			cJSON_Delete(rules);
			cJSON_Delete(issues);
			die("vnutosonar: process message");
		}
	}
	cJSON_Delete(root);

	if (write_payload(rules, issues) != 0) {
		cJSON_Delete(rules);
		cJSON_Delete(issues);
		die("vnutosonar: write %s", OUT_PATH);
	}
	cJSON_Delete(rules);
	cJSON_Delete(issues);

	printf("vnutosonar: %d issue(s) (%d error(s), %d warning(s)) -> %s\n",
		nissues, nerrors, nwarnings, OUT_PATH);

	if (nerrors > 0 && !soft_mode)
		return 1;
	return 0;
}

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <time.h>
#include "hardv.h"

static char *path;
static FILE *fp;
static size_t lineno;
static int markdown_mode;
static char passthrough_buf[MAXN];
static size_t passthrough_len;
static int in_block;
static char *block_fence_open;

static void
invalid(char *msg)
{
	err("%s, line %zu: %s", path, lineno, msg);
}

static char *
detectfence(char *line)
{
	char *lang;

	if (strncmp(line, "```", 3) != 0)
		return NULL;

	lang = line + 3;
	while (*lang == ' ' || *lang == '\t')
		lang++;

	if (strncmp(lang, "hardv", 5) == 0 || strncmp(lang, "{hardv", 6) == 0)
		return strdup(line);

	return NULL;
}

static char *
readline(void)
{
	char buf[MAXN];
	int ch;
	size_t n;

	n = 0;
	while ((ch = getc(fp)) != EOF) {
		if (n+1 == MAXN)
			err("line too large");
		buf[n++] = ch;
		if (ch == '\n') {
			lineno++;
			break;
		}
	}

	if (n == 0)
		return NULL;

	buf[n] = '\0';
	return strdup(buf);
}

static char *
parsehead(void)
{
	char buf[MAXN], *s;
	int ch;
	size_t n;

	n = 0;
	while (isspace((unsigned char)(ch=getc(fp)))) {
		if (n+1 == MAXN) err("head too large");
		if ((buf[n++]=ch) == '\n') lineno++;
	}
	ungetc(ch, fp);
	buf[n] = '\0';
	if (n>0 && buf[n-1]!='\n' && ch!=EOF) invalid("unexpected space");
	if (n == 0) return NULL;
	if (!(s=strdup(buf))) syserr();
	return s;
}

static char *
parsekey(void)
{
	char buf[MAXN], *s;
	int ch;
	size_t n;

	n = 0;
	while ((ch=getc(fp)) != EOF) {
		if (!strchr(KCHAR, ch)) break;
		if (n+1 == MAXN) err("key too large");
		if ((buf[n++]=ch) == '\n') lineno++;
	}
	ungetc(ch, fp);
	buf[n] = '\0';
	if (n == 0) return NULL;
	if (!(s=strdup(buf))) syserr();
	return s;
}

static char *
parseval(void)
{
	char buf[MAXN], ahead, *s;
	int ch;
	size_t n;

	ch = ungetc(getc(fp), fp);
	if (ch == EOF) return NULL;
	if (ch != '\t' && ch != '\n') invalid("expect tab or newline");
	n = 0;
	while ((ch=getc(fp)) != EOF) {
		if (n+1 == MAXN) err("value too large");
		if ((buf[n++]=ch) == '\n') lineno++;
		ahead = ungetc(getc(fp), fp);
		if (ch == '\n' && ahead != '\t' && ahead != '\n')
			break;
	}
	buf[n] = '\0';
	if (n == 0) return NULL;
	if (!(s=strdup(buf))) syserr();
	return s;
}

static struct field *
parsefield(void)
{
	struct field *p;
	char *key, *val;

	if (!(key=parsekey())) return NULL;
	val = parseval();
	if ((p=malloc(sizeof *p)) == NULL) syserr();
	p->key = key;
	p->val = val;
	p->next = NULL;
	return p;
}

static char *
parsetail(void)
{
	size_t n;
	int ch;
	char buf[MAXN], *s;

	ch = ungetc(getc(fp), fp);
	if (ch == EOF) return NULL;
	if (ch != '%') invalid("expect '%'");
	n = 0;
	while ((ch=getc(fp)) != EOF) {
		if (n+1 == MAXN) err("tail too large");
		if ((buf[n++]=ch) == '\n') {
			lineno++;
			break;
		}
	}
	buf[n] = '\0';
	if (n == 0) return NULL;
	if (!(s=strdup(buf))) syserr();
	return s;
}

static struct field *
reverse(struct field *f)
{
	struct field *r, *s;

	r = NULL;
	while (f) {
		s = f->next;
		f->next = r;
		r = f;
		f = s;
	}
	return r;
}

void
parseinit(char *file, int markdown)
{
	path = file;
	lineno = 1;
	markdown_mode = markdown;
	passthrough_len = 0;
	passthrough_buf[0] = '\0';
	in_block = 0;
	block_fence_open = NULL;
	fp = fopen(path, "r");
	if (!fp) syserr();
}

void
parsedone(void)
{
	fclose(fp);
}

struct card *
parsecard(struct card *dst)
{
	struct field *f;
	char *line, *fence;
	int ch;

	if (!(dst->file=strdup(path))) syserr();
	dst->is_passthrough = 0;
	dst->fence_open = NULL;
	dst->fence_close = NULL;

	/* Vanilla mode - use original logic */
	if (!markdown_mode) {
		dst->head = parsehead();
		dst->field = NULL;
		while ((f=parsefield()) != NULL) {
			f->next = dst->field;
			dst->field = f;
		}
		dst->field = reverse(dst->field);
		dst->tail = parsetail();
		if (!dst->head && !dst->field && !dst->tail) return NULL;
		return dst;
	}

	/* Markdown mode */
	/* If we're in a block from a previous passthrough card, use saved fence */
	if (in_block) {
		dst->fence_open = block_fence_open;
		block_fence_open = NULL;

		/* Parse head, fields */
		dst->head = parsehead();
		dst->field = NULL;
		while ((f=parsefield()) != NULL) {
			f->next = dst->field;
			dst->field = f;
		}
		dst->field = reverse(dst->field);

		/* Check what comes next: %% separator or closing fence */
		ch = ungetc(getc(fp), fp);
		dst->tail = NULL;
		dst->fence_close = NULL;

		if (ch == '%') {
			/* Line starts with %, call parsetail */
			dst->tail = parsetail();
			/* After tail, check if next line is closing fence */
			ch = ungetc(getc(fp), fp);
		}

		if (ch != EOF && ch != '%') {
			/* Check if it's a closing fence */
			long pos = ftell(fp);
			size_t save_lineno = lineno;
			line = readline();
			if (line && strncmp(line, "```", 3) == 0 && line[3] != '`') {
				dst->fence_close = line;
				in_block = 0;
			} else {
				/* Not a closing fence, put it back */
				fseek(fp, pos, SEEK_SET);
				lineno = save_lineno;
				if (line) free(line);
			}
		}

		return dst;
	}

	while ((line = readline()) != NULL) {
		/* Check for closing fence when in block */
		if (in_block && strncmp(line, "```", 3) == 0 && line[3] != '`') {
			dst->fence_close = line;
			in_block = 0;
			if (block_fence_open) {
				free(block_fence_open);
				block_fence_open = NULL;
			}
			return dst;
		}

		/* Check for hardv fence when not in block */
		if (!in_block && (fence = detectfence(line)) != NULL) {
			/* Return passthrough card if we have accumulated content */
			if (passthrough_len > 0) {
				dst->is_passthrough = 1;
				dst->head = strdup(passthrough_buf);
				dst->field = NULL;
				dst->tail = NULL;
				passthrough_buf[0] = '\0';
				passthrough_len = 0;
				block_fence_open = fence;
				in_block = 1;
				free(line);
				return dst;
			}

			/* Start parsing hardv block */
			dst->fence_open = fence;
			in_block = 1;
			free(line);

			/* Parse head, fields */
			dst->head = parsehead();
			dst->field = NULL;
			while ((f=parsefield()) != NULL) {
				f->next = dst->field;
				dst->field = f;
			}
			dst->field = reverse(dst->field);

			/* Check what comes next: %% separator or closing fence */
			ch = ungetc(getc(fp), fp);
			dst->tail = NULL;
			dst->fence_close = NULL;

			if (ch == '%') {
				/* Line starts with %, call parsetail */
				dst->tail = parsetail();
				/* After tail, check if next line is closing fence */
				ch = ungetc(getc(fp), fp);
			}

			if (ch != EOF && ch != '%') {
				/* Check if it's a closing fence */
				long pos = ftell(fp);
				size_t save_lineno = lineno;
				line = readline();
				if (line && strncmp(line, "```", 3) == 0 && line[3] != '`') {
					dst->fence_close = line;
					in_block = 0;
					if (block_fence_open) {
						free(block_fence_open);
						block_fence_open = NULL;
					}
				} else {
					/* Not a closing fence, put it back */
					fseek(fp, pos, SEEK_SET);
					lineno = save_lineno;
					if (line) free(line);
				}
			}

			return dst;
		}

		/* Accumulate passthrough content */
		if (!in_block) {
			if (passthrough_len + strlen(line) + 1 >= MAXN)
				err("passthrough buffer too large");
			strcpy(passthrough_buf + passthrough_len, line);
			passthrough_len += strlen(line);
		}

		free(line);
	}

	/* EOF - return final passthrough card if any */
	if (passthrough_len > 0) {
		dst->is_passthrough = 1;
		dst->head = strdup(passthrough_buf);
		dst->field = NULL;
		dst->tail = NULL;
		passthrough_buf[0] = '\0';
		passthrough_len = 0;
		return dst;
	}

	return NULL;
}

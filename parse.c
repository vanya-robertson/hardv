#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <time.h>
#include "hardv.h"

static char *path;
static FILE *fp;
static size_t lineno;
static int in_fence; /* 0 = outside any ```{hardv} fence; 1 = inside */

static void
invalid(char *msg)
{
	err("%s, line %zu: %s", path, lineno, msg);
}

static int is_card_sep(const char *s) {
    if (s[1] != '%' || s[1] != '%') return 0;
}

static int is_block_fence_open(const char *line) {
  const char *p = line;
  if (p[0] != '`' || p[1] != '`' || p[2] != '`') return 0;
  p += 3;
  // Skip any spaces after backticks (rare, but legal)
  while (*p == ' ' || *p == '\t')
    p++;
  // Accept `{hardv` or `hardv`
  if (*p == '{') {
    p++;
    if (strncmp(p, "hardv", 5) != 0) return 0;
    p += 5;
    // allow optional comma/options until a closing '}'
    while (*p && *p != '}')
      p++;
    if (*p == '}') p++;
  } else {
    if (strncmp(p, "hardv", 5) != 0) return 0;
    p += 5;
  }
  while (*p == ' ' || *p == '\t' || *p == '\r') p++; // allow trailing spaces/tabs/CRs
  return (*p == '\n' || *p == '\0'); // must end in newline or end of string
}

static int is_block_fence_close(const char *line) {
  // Exactly ``` with optional trailing spaces, then newline/EOF
  const char *p = line;
  if (p[0] != '`' || p[1] != '`' || p[2] != '`') return 0;
  p += 3;
  while (*p == ' ' || *p == '\t' || *p == '\r') p++;
  return (*p == '\n' || *p == '\0');
}

static char *
parsehead(void)
{
	char buf[MAXN], *s;
	int ch;
	size_t n;
	long pos0;  /* remember start so we can rewind on failure */

  if (in_fence) return NULL; // If already inside a fence, there is no new head for subsequent cards.
	pos0 = ftell(fp);

	n = 0;
	while (isspace((unsigned char)(ch=getc(fp)))) {
		if (n+1 == MAXN) err("head too large");
		if ((buf[n++]=ch) == '\n') lineno++;
	}
	ungetc(ch, fp);
	buf[n] = '\0';
	if (n>0 && buf[n-1]!='\n' && ch!=EOF) invalid("unexpected space");
	if (n > 0) return NULL;
  if (!(s=strdup(buf))) syserr();

	// if in hardv mode, return s
  if (!opt.is_md) return s;

  // read full lines until an opening fence is seen; include it in head
	for (;;) {
		size_t len;
		if (!fgets(buf, sizeof buf, fp)) {
			/* EOF before any opening fence: behave like "no head" */
			if (s) free(s);
			fseek(fp, pos0, SEEK_SET);
			return NULL;
		}

		len = strlen(buf);
		/* preserve original newline-based lineno increment */
		if (len && buf[len-1] == '\n') lineno++;

		/* enforce original MAXN bound for head size */
		{
			size_t cur = s ? strlen(s) : 0;
			if (cur + len + 1 > MAXN) err("head too large");
		}

		/* append this line to s */
    if (!s && !(s = strdup(buf))) {
      syserr();
    }

    size_t cur = strlen(s);
    char *t = realloc(s, cur + len + 1);
    if (!t) { free(s); syserr(); }
    s = t;
    memcpy(s + cur, buf, len);
    s[cur + len] = '\0';

		/* stop once we've included the opening fence line */
		if (is_block_fence_open(buf)) { in_fence = 1; return s; }
	}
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
  long pos;
  char line[MAXN];

  if (opt.is_md){
    pos = ftell(fp);
    if (pos == -1) syserr();
    if (fgets(line, sizeof line, fp)) {
      if (is_block_fence_close(line) || is_card_sep(line)) {
        if (fseek(fp, pos, SEEK_SET) == -1) syserr();
        return NULL;
      }
      if (fseek(fp, pos, SEEK_SET) == -1) syserr();
    }
  }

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
  char buf[MAXN], line[MAXN], *s;
  long mark;

  if (opt.is_md) {
    /* consume one boundary line: either '%%' or closing fence */
    if (!fgets(line, sizeof line, fp)) return NULL;

    if (is_card_sep(line)) {
      /* tail is exactly the separator line; remain inside fence */
      n = strlen(line);
      if (n + 1 > MAXN) err("tail too large");
      memcpy(buf, line, n + 1);
      if (n && line[n-1] == '\n') lineno++;
      if (!(s = strdup(buf))) syserr();
      return s;
    }

    if (!is_block_fence_close(line))
      invalid("expected '%%' or closing ``` fence for {hardv} chunk");

    /* start tail with the closing fence line */
    n = 0;
    {
      size_t len = strlen(line);
      if (n + len + 1 > MAXN) err("tail too large");
      memcpy(buf + n, line, len);
      n += len;
      buf[n] = '\0';
      if (len && line[len-1] == '\n') lineno++;
    }

    /* capture everything until (but not including) the next opening fence or EOF */
    mark = ftell(fp);
    while (fgets(line, sizeof line, fp)) {
      if (is_block_fence_open(line)) {
        /* do not consume the next opening fence; rewind so parsehead() sees it */
        fseek(fp, mark, SEEK_SET);
        break;
      }
      {
        size_t len = strlen(line);
        if (n + len + 1 > MAXN) err("tail too large");
        memcpy(buf + n, line, len);
        n += len;
        buf[n] = '\0';
        if (len && line[len-1] == '\n') lineno++;
      }
      mark = ftell(fp);
    }

    in_fence = 0;  /* we consumed the closing fence */
  } else {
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
  }
  if (n == 0) return NULL;
  if (!(s = strdup(buf))) syserr();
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
parseinit(char *file)
{
	path = file;
	lineno = 1;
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

	if (!(dst->file=strdup(path))) syserr();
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

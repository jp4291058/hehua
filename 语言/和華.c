/* ============================================================================
 *  和華（Waka / わか） —— 一個用中文與日本語共同生長的语言
 *  單檔實作：詞法・語法・AST・樹遍歷解釋器・GC・內建原語・內嵌標準庫・原生瀏覽器
 *
 *  設計原則：
 *    - 語法骨架是日語助詞句（は／を／に／ならば／終わり），詞彙兼採中文與日語。
 *    - 沒有大括號、分號、縮排區塊、C 風格 if/for/while/def。
 *    - 所有應用（含 HTTP 後端、前端頁面、標準庫）都用和華语言書寫；
 *      C 只提供语言原語（檔案、網路、時間、圖形）與這台解釋器/瀏覽器本身。
 *    - 瀏覽器是 Win32 原生視窗 + 自繪排版，完全不使用 HTML/CSS/WebView/JS。
 * ========================================================================== */

#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <math.h>
#include <time.h>
#include <setjmp.h>
#include <errno.h>
#include <ctype.h>
#include <limits.h>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <windows.h>
#  include <wchar.h>
#  include <io.h>
#  include <fcntl.h>
#else
#  include <unistd.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#endif

/* 和華浏览器 — 原生 UI 引擎合約（win32 + GDI/GDI+，禁止 HTML/CSS/WebView）
 * 本引擎的完整實作已內嵌於本檔後半（「內嵌模組 B」）。
 * 這個標頭只使用 C 與 Win32 基本型別；不由其他语言/執行期支撐。
 */
#ifndef WAKA_UI_ENGINE_H
#define WAKA_UI_ENGINE_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_VBOX = 0,      /* vertical container */
    UI_HBOX,          /* horizontal container */
    UI_CARD,          /* card container (rounded surface) */
    UI_HEADING,       /* large heading, expr -> text */
    UI_SUBHEADING,    /* medium heading, expr -> text */
    UI_PARAGRAPH,     /* body paragraph, wraps, expr -> text */
    UI_TEXT,          /* small text/label, expr -> text */
    UI_BUTTON,        /* button, expr -> label, handler optional */
    UI_INPUT,         /* single-line text field, expr -> placeholder, handler on change */
    UI_CHECKBOX,      /* checkbox, expr -> label, handler on change */
    UI_PROGRESS,      /* progress bar, expr -> number string 0..100 */
    UI_DIVIDER,       /* horizontal rule, expr ignored */
    UI_SPACER,        /* vertical gap, expr -> pixels (default 12) */
    UI_COND           /* conditional container; expr -> 真/偽; hidden when false */
} UiKind;

typedef struct UiNode UiNode;
struct UiNode {
    UiKind kind;
    void *expr;                 /* opaque UiBind* : evaluated to display text on paint */
    void *handler;              /* opaque UiBind* : event handler block (button/input/checkbox) */
    UiNode *parent;
    UiNode **children;
    int child_count;
    int child_cap;
    void *priv;                 /* engine-private; owned by engine */
};

typedef struct UiPage UiPage;
struct UiPage {
    char *title;                /* UTF-8, owned by page */
    int width;                  /* logical client width in px (96 dpi basis) */
    int height;
    char *source_path;          /* UTF-8, shown in browser chrome, may be NULL */
    UiNode *root;               /* UI_VBOX, created by ui_page_new */
    void *priv;                 /* engine-private */
};

typedef struct UiCallbacks {
    void *ctx;                  /* interpreter pointer */
    /* Evaluate a UI expression to display text.
     * Return: malloc'ed UTF-8 string (engine frees), or NULL on error. */
    char *(*eval_text)(void *ctx, void *expr);
    /* Run an event handler. value semantics:
     *   button:   value == NULL
     *   input:    value == current UTF-8 text
     *   checkbox: value == "真" or "偽"
     * Return 0 on success, nonzero on error. On error the callback reports via report_error. */
    int (*run_handler)(void *ctx, void *handler, const char *value);
    /* Show a transient error toast/bar. message UTF-8. Optional (may be NULL). */
    void (*report_error)(void *ctx, const char *message);
} UiCallbacks;

/* Create page and its root UI_VBOX. width/height <= 0 use defaults (1000x720).
 * Strings are copied. */
UiPage *ui_page_new(const char *title, int width, int height, const char *source_path);
void ui_page_set_callbacks(UiPage *page, UiCallbacks cb);

/* Node tree helpers (implementation in ui_engine.c; lead calls these). */
UiNode *ui_node_new(UiKind kind, void *expr);
void ui_node_set_handler(UiNode *node, void *handler);
void ui_node_append(UiNode *parent, UiNode *child);
void ui_page_append_root(UiPage *page, UiNode *child); /* convenience: append to page->root */

/* Interactive native window. Blocks until window closed. Returns 0 normally. */
int ui_page_run(UiPage *page);

/* Headless render to 24-bit BMP, identical layout/theme to the interactive window,
 * including the browser chrome. Full-page height is used when content is taller
 * than the page height. Returns 0 on success. */
int ui_page_render_bmp(UiPage *page, const char *bmp_path);

/* Show a transient error toast in the native window. Safe to call from callbacks. */
void ui_page_show_error(UiPage *page, const char *message);

/* Free page, nodes, engine-private state. */
void ui_page_free(UiPage *page);

#ifdef __cplusplus
}
#endif
#endif

/* 和華網絡原語 — Win32 Winsock 薄封裝（由 net-engineer 實作）
 * 只提供 TCP 原語；HTTP 由和華標準庫/作品用這些原語實作。
 * handle 為 intptr_t；0 表示失敗。所有字串為 UTF-8 bytes。
 */
#ifndef WAKA_NET_WIN32_H
#define WAKA_NET_WIN32_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int waka_net_init(void);                 /* WSAStartup；可重複呼叫；0 成功 */
void waka_net_cleanup(void);

/* 監聽 0.0.0.0:port；回傳 listener handle，失敗 0。 */
intptr_t waka_net_listen(int port);
/* 阻塞 accept；回傳 client handle，失敗 0。 */
intptr_t waka_net_accept(intptr_t listener);
/* TCP 連線；回傳 socket handle，失敗 0。會做 IPv4 名稱解析。 */
intptr_t waka_net_connect(const char *host, int port);
/* 阻塞 recv 至多 max_bytes（1..1<<20）；回傳實際位元組，0=對端關閉/錯誤。 */
int waka_net_recv(intptr_t handle, char *buf, int max_bytes);
/* 送完全部 bytes；回傳送出位元組，-1=錯誤。 */
int waka_net_send(intptr_t handle, const char *buf, int len);
void waka_net_close(intptr_t handle);

#ifdef __cplusplus
}
#endif
#endif


/* ==========================================================================
 * 0. 小工具
 * ======================================================================== */

static void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) { fprintf(stderr, "和華: 記憶體不足\n"); exit(70); }
    return p;
}
static void *xcalloc(size_t n, size_t s) {
    void *p = calloc(n ? n : 1, s ? s : 1);
    if (!p) { fprintf(stderr, "和華: 記憶體不足\n"); exit(70); }
    return p;
}
static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) { fprintf(stderr, "和華: 記憶體不足\n"); exit(70); }
    return q;
}
static char *xstrdup(const char *s) {
    size_t n = strlen(s);
    char *p = (char *)xmalloc(n + 1);
    memcpy(p, s, n + 1);
    return p;
}
static char *xstrndup(const char *s, size_t n) {
    char *p = (char *)xmalloc(n + 1);
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

/* 可增長位元組緩衝區 */
typedef struct Buf { char *p; size_t len, cap; } Buf;
static void buf_init(Buf *b) { b->p = NULL; b->len = b->cap = 0; }
static void buf_reserve(Buf *b, size_t extra) {
    if (b->len + extra + 1 > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 64;
        while (nc < b->len + extra + 1) nc *= 2;
        b->p = (char *)xrealloc(b->p, nc);
        b->cap = nc;
    }
}
static void buf_putn(Buf *b, const char *s, size_t n) {
    buf_reserve(b, n); memcpy(b->p + b->len, s, n); b->len += n; b->p[b->len] = 0;
}
static void buf_puts(Buf *b, const char *s) { buf_putn(b, s, strlen(s)); }
static void buf_putc(Buf *b, char c) { buf_putn(b, &c, 1); }
static void buf_put_int(Buf *b, long long v) {
    char t[32]; snprintf(t, sizeof t, "%lld", v); buf_puts(b, t);
}
static void buf_put_double(Buf *b, double v) {
    char t[64];
    if (isnan(v)) { buf_puts(b, "無"); return; }
    if (isinf(v)) { buf_puts(b, v < 0 ? "-∞" : "∞"); return; }
    if (v == 0) v = 0; /* -0 -> 0 */
    snprintf(t, sizeof t, "%.15g", v);
    if (!strchr(t, '.') && !strchr(t, 'e') && !strchr(t, 'E') &&
        strlen(t) < 40) {
        strcat(t, ".0");
    }
    buf_puts(b, t);
}
static char *buf_take(Buf *b) {
    if (!b->p) { b->p = (char *)xmalloc(1); b->p[0] = 0; }
    char *r = b->p; b->p = NULL; b->len = b->cap = 0; return r;
}
static void buf_free(Buf *b) { free(b->p); b->p = NULL; b->len = b->cap = 0; }

/* UTF-8 編碼／解碼 */
static int utf8_encode(uint32_t cp, char out[5]) {
    if (cp <= 0x7F) { out[0] = (char)cp; out[1] = 0; return 1; }
    if (cp <= 0x7FF) {
        out[0] = (char)(0xC0 | (cp >> 6)); out[1] = (char)(0x80 | (cp & 0x3F));
        out[2] = 0; return 2;
    }
    if (cp <= 0xFFFF) {
        out[0] = (char)(0xE0 | (cp >> 12)); out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F)); out[3] = 0; return 3;
    }
    if (cp <= 0x10FFFF) {
        out[0] = (char)(0xF0 | (cp >> 18)); out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[3] = (char)(0x80 | (cp & 0x3F));
        out[4] = 0; return 4;
    }
    out[0] = '?'; out[1] = 0; return 1;
}
/* 解一個碼位；回傳消耗位元組；非法回傳 1 且 cp='?' */
static int utf8_decode(const char *s, uint32_t *cp) {
    const unsigned char *u = (const unsigned char *)s;
    if (u[0] < 0x80) { *cp = u[0]; return 1; }
    if ((u[0] & 0xE0) == 0xC0 && (u[1] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(u[0] & 0x1F) << 6) | (u[1] & 0x3F); return 2;
    }
    if ((u[0] & 0xF0) == 0xE0 && (u[1] & 0xC0) == 0x80 && (u[2] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(u[0] & 0x0F) << 12) | ((uint32_t)(u[1] & 0x3F) << 6) | (u[2] & 0x3F);
        return 3;
    }
    if ((u[0] & 0xF8) == 0xF0 && (u[1] & 0xC0) == 0x80 && (u[2] & 0xC0) == 0x80 && (u[3] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(u[0] & 0x07) << 18) | ((uint32_t)(u[1] & 0x3F) << 12) |
              ((uint32_t)(u[2] & 0x3F) << 6) | (u[3] & 0x3F);
        return 4;
    }
    *cp = '?'; return 1;
}
static size_t utf8_cp_count(const char *s) {
    size_t n = 0;
    while (*s) { uint32_t cp; s += utf8_decode(s, &cp); n++; }
    return n;
}
static size_t utf8_cp_offset(const char *s, size_t cp_index) {
    size_t i = 0;
    while (i < cp_index && *s) { uint32_t cp; s += utf8_decode(s, &cp); i++; }
    return (size_t)(s - (s - 0)); /* placeholder, 不使用 */
}
/* 回傳指向第 n 個碼位的位元組指標（n 超過長度回 Null） */
static const char *utf8_at(const char *s, size_t n) {
    size_t i = 0;
    while (i < n && *s) { uint32_t cp; s += utf8_decode(s, &cp); i++; }
    return (i == n) ? s : NULL;
}
static char *utf8_substr(const char *s, long start, long count) {
    size_t total = utf8_cp_count(s);
    if (start < 0) start = (long)total + start;
    if (start < 0) start = 0;
    if ((size_t)start > total) return xstrdup("");
    const char *a = utf8_at(s, (size_t)start);
    if (!a) return xstrdup("");
    const char *b = a;
    if (count < 0) count = (long)total - start;
    for (long i = 0; i < count && *b; i++) { uint32_t cp; b += utf8_decode(b, &cp); }
    return xstrndup(a, (size_t)(b - a));
}
static int buf_put_utf8(Buf *b, uint32_t cp) {
    char t[5]; int n = utf8_encode(cp, t); buf_putn(b, t, (size_t)n); return n;
}

/* UTF-8 <-> UTF-16（Windows 路徑/環境/圖形用） */
#ifdef _WIN32
static wchar_t *u8_to_w(const char *s) {
    if (!s) return NULL;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (n <= 0) n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = (wchar_t *)xmalloc((size_t)n * sizeof(wchar_t));
    if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n)) { free(w); return NULL; }
    return w;
}
static char *w_to_u8(const wchar_t *w) {
    if (!w) return NULL;
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    char *s = (char *)xmalloc((size_t)n);
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL)) { free(s); return NULL; }
    return s;
}
#endif

/* ==========================================================================
 * 1. 詞法分析
 * ======================================================================== */

typedef enum {
    T_EOF = 0,
    T_NUM, T_FLOAT, T_STR, T_IDENT,
    T_END,                 /* 。 */
    T_LPAREN, T_RPAREN, T_LBRACKET, T_RBRACKET,
    T_LCALL, T_RCALL,      /* 〈 〉 */
    T_LLIST, T_RLIST,      /* 【 】 */
    T_COMMA, T_ARROW,
    T_PLUS, T_MINUS, T_STAR, T_SLASH, T_PERCENT,
    T_EQ, T_NE, T_LT, T_LE, T_GT, T_GE, T_AND, T_OR, T_BANG, T_ASSIGN,
    T_LET, T_CONST, T_FN, T_HA, T_NI, T_WO, T_PUT, T_SHOW, T_RET,
    T_IF, T_THEN, T_ELSE, T_WHILE, T_WHILE_END, T_EACH, T_ABOUT,
    T_BREAK, T_CONTINUE, T_ENDKW, T_TRUE, T_FALSE, T_NULL, T_DICT,
    T_PAGE, T_OPEN, T_WIDTH, T_HEIGHT,
    T_H1, T_H2, T_PARA, T_LABEL, T_BUTTON, T_INPUT, T_CHECK,
    T_PROGRESS, T_DIVIDER, T_SPACER, T_PLACE, T_ONCLICK, T_ONCHANGE,
    T_VBOX, T_HBOX, T_CARD, T_BEGIN, T_CLOSE, T_COND
} TokKind;

typedef struct Token {
    TokKind kind;
    int line, col;
    long long ival;
    double fval;
    char *text;
    size_t len;
} Token;

typedef struct { const char *word; TokKind kind; } KwEntry;
static const KwEntry KEYWORDS[] = {
    /* 宣告／函式 */
    { "値", T_LET }, { "変数", T_LET }, { "变量", T_LET }, { "變數", T_LET },
    { "定数", T_CONST }, { "常量", T_CONST },
    { "関数", T_FN }, { "函数", T_FN },
    { "は", T_HA }, { "に", T_NI }, { "を", T_WO },
    { "入れよ", T_PUT }, { "代入せよ", T_PUT }, { "存入せよ", T_PUT },
    { "表示せよ", T_SHOW }, { "打印", T_SHOW }, { "显示", T_SHOW }, { "顯示", T_SHOW },
    { "返せ", T_RET }, { "返回", T_RET },
    /* 控制 */
    { "もし", T_IF }, { "如果", T_IF }, { "若", T_IF },
    { "ならば", T_THEN }, { "なら", T_THEN }, { "那么", T_THEN }, { "則", T_THEN }, { "则", T_THEN },
    { "そうでなければ", T_ELSE }, { "否则", T_ELSE }, { "否則", T_ELSE }, { "不然", T_ELSE }, { "それ以外", T_ELSE },
    { "繰り返し", T_WHILE }, { "循环", T_WHILE }, { "循環", T_WHILE },
    { "の間", T_WHILE_END }, { "之间", T_WHILE_END }, { "之間", T_WHILE_END }, { "期間", T_WHILE_END },
    { "各", T_EACH }, { "每个", T_EACH }, { "每個", T_EACH },
    { "について", T_ABOUT },
    { "抜けよ", T_BREAK }, { "跳出", T_BREAK }, { "断て", T_BREAK },
    { "続けよ", T_CONTINUE }, { "继续", T_CONTINUE }, { "繼續", T_CONTINUE }, { "続け", T_CONTINUE },
    { "終わり", T_ENDKW }, { "終", T_ENDKW }, { "结束", T_ENDKW }, { "結束", T_ENDKW }, { "完了", T_ENDKW },
    { "真", T_TRUE }, { "偽", T_FALSE }, { "假", T_FALSE },
    { "無", T_NULL }, { "无", T_NULL }, { "なし", T_NULL },
    { "辞", T_DICT }, { "辞書", T_DICT }, { "字典", T_DICT }, { "词典", T_DICT }, { "詞典", T_DICT },
    /* 瀏覽器／前端 */
    { "画面", T_PAGE }, { "页面", T_PAGE }, { "頁", T_PAGE }, { "頁面", T_PAGE },
    { "開く", T_OPEN }, { "打开", T_OPEN }, { "開啟", T_OPEN }, { "开启", T_OPEN },
    { "幅", T_WIDTH }, { "宽", T_WIDTH }, { "寬", T_WIDTH },
    { "高さ", T_HEIGHT }, { "高", T_HEIGHT }, { "高度", T_HEIGHT },
    { "見出し", T_H1 }, { "标题", T_H1 }, { "標題", T_H1 },
    { "中見出し", T_H2 }, { "副标题", T_H2 }, { "副標題", T_H2 },
    { "段落", T_PARA }, { "正文", T_PARA },
    { "文字", T_LABEL }, { "文本", T_LABEL },
    { "ボタン", T_BUTTON }, { "按钮", T_BUTTON }, { "按鈕", T_BUTTON },
    { "入力", T_INPUT }, { "输入", T_INPUT }, { "輸入", T_INPUT },
    { "切替", T_CHECK }, { "勾选", T_CHECK }, { "勾選", T_CHECK },
    { "進捗", T_PROGRESS }, { "进度", T_PROGRESS }, { "進度", T_PROGRESS },
    { "区切り", T_DIVIDER }, { "分隔", T_DIVIDER },
    { "余白", T_SPACER }, { "间距", T_SPACER }, { "間距", T_SPACER },
    { "置く", T_PLACE }, { "放置", T_PLACE },
    { "押されたら", T_ONCLICK }, { "按下时", T_ONCLICK }, { "按下時", T_ONCLICK },
    { "変えられたら", T_ONCHANGE }, { "改变时", T_ONCHANGE }, { "改變時", T_ONCHANGE }, { "変更されたら", T_ONCHANGE },
    { "縦組", T_VBOX }, { "竖排", T_VBOX }, { "縱排", T_VBOX }, { "纵向", T_VBOX }, { "縱向", T_VBOX },
    { "横組", T_HBOX }, { "横排", T_HBOX }, { "橫排", T_HBOX }, { "横向", T_HBOX },
    { "囲み", T_CARD }, { "卡片", T_CARD },
    { "条件組", T_COND }, { "条件组", T_COND }, { "條件組", T_COND },
    { "始める", T_BEGIN }, { "开始", T_BEGIN }, { "開始", T_BEGIN },
    { NULL, T_EOF }
};

static TokKind keyword_kind(const char *w) {
    for (int i = 0; KEYWORDS[i].word; i++)
        if (strcmp(KEYWORDS[i].word, w) == 0) return KEYWORDS[i].kind;
    return T_IDENT;
}

typedef struct Lexer {
    const char *src;
    size_t pos, len;
    int line, col;
    char err[512];
    Token *toks;
    int ntoks, cap;
} Lexer;

static void lex_error(Lexer *lx, const char *fmt, ...) {
    if (lx->err[0]) return;
    char m[400]; va_list ap; va_start(ap, fmt); vsnprintf(m, sizeof m, fmt, ap); va_end(ap);
    snprintf(lx->err, sizeof lx->err, "第 %d 行第 %d 列：%s", lx->line, lx->col, m);
}
static void lex_push(Lexer *lx, Token t) {
    if (lx->ntoks == lx->cap) {
        lx->cap = lx->cap ? lx->cap * 2 : 128;
        lx->toks = (Token *)xrealloc(lx->toks, (size_t)lx->cap * sizeof(Token));
    }
    lx->toks[lx->ntoks++] = t;
}
static int is_word_byte(unsigned char c) {
    return (c >= 0x80) || isalnum(c) || c == '_';
}
/* 詞掃描時遇到下列全角標點要停下來（否則「表示〈...〉。」會被吃成一個詞） */
static int is_word_stop_at(const char *s, size_t pos, size_t len) {
    const unsigned char *u = (const unsigned char *)s + pos;
    if (pos + 2 >= len) return 0;
    if (u[0] == 0xE3 && u[1] == 0x80 && (u[2] == 0x81 || u[2] == 0x82 || u[2] == 0x88 ||
        u[2] == 0x89 || u[2] == 0x8C || u[2] == 0x8D || u[2] == 0x90 || u[2] == 0x91)) return 1;
    if (u[0] == 0xE2 && u[1] == 0x86 && u[2] == 0x92) return 1;      /* → */
    if (u[0] == 0xEF && u[1] == 0xBC && (u[2] == 0x8C || u[2] == 0x9A)) return 1; /* ，： */
    if (u[0] == 0xE2 && u[1] == 0x80 && u[2] == 0xBB) return 1;      /* ※ */
    return 0;
}
static int hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* 回傳 0 成功，-1 失敗（錯誤在 lx->err） */
static int lex_all(Lexer *lx) {
    const char *s = lx->src;
    while (lx->pos < lx->len) {
        unsigned char c = (unsigned char)s[lx->pos];
        int startline = lx->line, startcol = lx->col;
        if (c == '\n') { lx->pos++; lx->line++; lx->col = 1; continue; }
        if (c == '\r' || c == ' ' || c == '\t' || c == '\f' || c == '\v') { lx->pos++; lx->col++; continue; }
        if (c == 0xEF && lx->pos + 2 < lx->len && (unsigned char)s[lx->pos+1] == 0xBB && (unsigned char)s[lx->pos+2] == 0xBF) {
            lx->pos += 3; continue;
        }
        /* 註解：※ 到行尾 */
        if (c == 0xE2 && lx->pos + 2 < lx->len && (unsigned char)s[lx->pos+1] == 0x80 && (unsigned char)s[lx->pos+2] == 0xBB) {
            while (lx->pos < lx->len && s[lx->pos] != '\n') lx->pos++;
            continue;
        }
        /* 字串 「...」 */
        if (c == 0xE3 && lx->pos + 2 < lx->len && (unsigned char)s[lx->pos+1] == 0x80 && (unsigned char)s[lx->pos+2] == 0x8C) {
            lx->pos += 3; lx->col++;
            Buf b; buf_init(&b);
            int closed = 0;
            while (lx->pos < lx->len) {
                unsigned char d = (unsigned char)s[lx->pos];
                if (d == 0xE3 && lx->pos + 2 < lx->len && (unsigned char)s[lx->pos+1] == 0x80 && (unsigned char)s[lx->pos+2] == 0x8D) {
                    lx->pos += 3; lx->col++; closed = 1; break;
                }
                if (d == '\\') {
                    lx->pos++; lx->col++;
                    if (lx->pos >= lx->len) { lex_error(lx, "字串未結束"); buf_free(&b); return -1; }
                    unsigned char e = (unsigned char)s[lx->pos++]; lx->col++;
                    switch (e) {
                        case 'n': buf_putc(&b, '\n'); break;
                        case 't': buf_putc(&b, '\t'); break;
                        case 'r': buf_putc(&b, '\r'); break;
                        case '\\': buf_putc(&b, '\\'); break;
                        case '"': buf_putc(&b, '"'); break;
                        case '\'': buf_putc(&b, '\''); break;
                        case '0': buf_putc(&b, '\0'); break;
                        case 'u': {
                            if (lx->pos + 4 > lx->len) { lex_error(lx, "\\u 需要四位十六進位"); buf_free(&b); return -1; }
                            unsigned cp = 0; int ok = 1;
                            for (int k = 0; k < 4; k++) {
                                int h = hexval((unsigned char)s[lx->pos + k]);
                                if (h < 0) { ok = 0; break; }
                                cp = cp * 16 + (unsigned)h;
                            }
                            if (!ok) { lex_error(lx, "\\u 需要四位十六進位"); buf_free(&b); return -1; }
                            lx->pos += 4; lx->col += 4;
                            buf_put_utf8(&b, cp);
                            break;
                        }
                        default: {
                            /* 支援 \「 \」 這種全角引號轉義（位元組為 3 bytes，不能只吃一個 byte） */
                            if (e >= 0x80) {
                                /* 把已吃掉的 byte 與後續補回，視為一般字元 */
                                lx->pos--; lx->col--;
                                uint32_t cp; int n = utf8_decode(s + lx->pos, &cp);
                                buf_putn(&b, s + lx->pos, (size_t)n);
                                lx->pos += (size_t)n; lx->col += n;
                            } else {
                                lex_error(lx, "不認識的轉義字元 \\%c", e); buf_free(&b); return -1;
                            }
                        }
                    }
                    continue;
                }
                if (d == '\n') { lx->line++; lx->col = 1; }
                else lx->col++;
                buf_putc(&b, (char)d); lx->pos++;
            }
            if (!closed) { lex_error(lx, "字串未結束"); buf_free(&b); return -1; }
            Token t; memset(&t, 0, sizeof t); t.kind = T_STR; t.line = startline; t.col = startcol;
            t.len = b.len; t.text = buf_take(&b);
            lex_push(lx, t);
            continue;
        }
        /* 數字 */
        if (isdigit(c)) {
            size_t st = lx->pos;
            int is_float = 0;
            if (c == '0' && lx->pos + 1 < lx->len && (s[lx->pos+1] == 'x' || s[lx->pos+1] == 'X')) {
                lx->pos += 2;
                while (lx->pos < lx->len && isxdigit((unsigned char)s[lx->pos])) lx->pos++;
            } else {
                while (lx->pos < lx->len && isdigit((unsigned char)s[lx->pos])) lx->pos++;
                if (lx->pos + 1 < lx->len && s[lx->pos] == '.' && isdigit((unsigned char)s[lx->pos+1])) {
                    is_float = 1; lx->pos++;
                    while (lx->pos < lx->len && isdigit((unsigned char)s[lx->pos])) lx->pos++;
                }
                if (lx->pos < lx->len && (s[lx->pos] == 'e' || s[lx->pos] == 'E')) {
                    size_t save = lx->pos;
                    size_t q = lx->pos + 1;
                    if (q < lx->len && (s[q] == '+' || s[q] == '-')) q++;
                    if (q < lx->len && isdigit((unsigned char)s[q])) {
                        is_float = 1; lx->pos = q + 1;
                        while (lx->pos < lx->len && isdigit((unsigned char)s[lx->pos])) lx->pos++;
                    } else lx->pos = save;
                }
            }
            if (lx->pos < lx->len && is_word_byte((unsigned char)s[lx->pos]) && (unsigned char)s[lx->pos] < 0x80) {
                lex_error(lx, "數字後有非法字元"); return -1;
            }
            char *num = xstrndup(s + st, lx->pos - st);
            Token t; memset(&t, 0, sizeof t); t.line = startline; t.col = startcol;
            if (is_float) { t.kind = T_FLOAT; t.fval = strtod(num, NULL); }
            else { t.kind = T_NUM; t.ival = strtoll(num, NULL, 0); }
            free(num);
            lx->col += (int)(lx->pos - st);
            lex_push(lx, t);
            continue;
        }
        /* 全角標點（必須在詞掃描之前；否則多位元組字元會被當成詞的一部分） */
        if (c == 0xE3 && lx->pos + 2 < lx->len) {
            unsigned char b1 = (unsigned char)s[lx->pos+1], b2 = (unsigned char)s[lx->pos+2];
            TokKind k = T_EOF;
            if (b1 == 0x80 && b2 == 0x82) k = T_END;            /* 。 */
            else if (b1 == 0x80 && b2 == 0x88) k = T_LCALL;      /* 〈 */
            else if (b1 == 0x80 && b2 == 0x89) k = T_RCALL;      /* 〉 */
            else if (b1 == 0x80 && b2 == 0x90) k = T_LLIST;      /* 【 */
            else if (b1 == 0x80 && b2 == 0x91) k = T_RLIST;      /* 】 */
            else if (b1 == 0x80 && b2 == 0x81) k = T_COMMA;      /* 、 */
            else if (b1 == 0x80 && b2 == 0x8D) { lex_error(lx, "多餘的右引號」"); return -1; }
            if (k != T_EOF) {
                Token t; memset(&t, 0, sizeof t); t.kind = k; t.line = startline; t.col = startcol;
                lx->pos += 3; lx->col += 1;
                lex_push(lx, t); continue;
            }
        }
        if (c == 0xE2 && lx->pos + 2 < lx->len) {
            unsigned char b1 = (unsigned char)s[lx->pos+1], b2 = (unsigned char)s[lx->pos+2];
            if (b1 == 0x86 && b2 == 0x92) { /* → */
                Token t; memset(&t, 0, sizeof t); t.kind = T_ARROW; t.line = startline; t.col = startcol;
                lx->pos += 3; lx->col += 1; lex_push(lx, t); continue;
            }
        }
        if (c == 0xEF && lx->pos + 2 < lx->len) {
            unsigned char b1 = (unsigned char)s[lx->pos+1], b2 = (unsigned char)s[lx->pos+2];
            if (b1 == 0xBC && b2 == 0x8C) { /* ， */
                Token t; memset(&t, 0, sizeof t); t.kind = T_COMMA; t.line = startline; t.col = startcol;
                lx->pos += 3; lx->col += 1; lex_push(lx, t); continue;
            }
            if (b1 == 0xBC && b2 == 0x9A) { /* ： */
                Token t; memset(&t, 0, sizeof t); t.kind = T_ARROW; t.line = startline; t.col = startcol;
                lx->pos += 3; lx->col += 1; lex_push(lx, t); continue;
            }
        }
        /* 識別字／關鍵詞 */
        if (is_word_byte(c)) {
            size_t st = lx->pos;
            while (lx->pos < lx->len && is_word_byte((unsigned char)s[lx->pos]) && !is_word_stop_at(s, lx->pos, lx->len)) lx->pos++;
            char *w = xstrndup(s + st, lx->pos - st);
            TokKind k = keyword_kind(w);
            Token t; memset(&t, 0, sizeof t); t.line = startline; t.col = startcol;
            t.len = lx->pos - st;
            if (k == T_IDENT) t.text = w; else free(w);
            t.kind = k;
            lx->col += (int)(lx->pos - st);
            lex_push(lx, t);
            continue;
        }
        /* 標點與運算子 */
        {
            TokKind k = T_EOF;
            int adv = 1;
            int two = 0;
            switch (c) {
                case '(': k = T_LPAREN; break;
                case ')': k = T_RPAREN; break;
                case '[': k = T_LBRACKET; break;
                case ']': k = T_RBRACKET; break;
                case ',': k = T_COMMA; break;
                case '+': k = T_PLUS; break;
                case '-': k = T_MINUS; break;
                case '*': k = T_STAR; break;
                case '/': k = T_SLASH; break;
                case '%': k = T_PERCENT; break;
                case '!':
                    if (lx->pos + 1 < lx->len && s[lx->pos+1] == '=') { k = T_NE; two = 1; } else k = T_BANG;
                    break;
                case '=':
                    if (lx->pos + 1 < lx->len && s[lx->pos+1] == '=') { k = T_EQ; two = 1; } else k = T_ASSIGN;
                    break;
                case '<':
                    if (lx->pos + 1 < lx->len && s[lx->pos+1] == '=') { k = T_LE; two = 1; } else k = T_LT;
                    break;
                case '>':
                    if (lx->pos + 1 < lx->len && s[lx->pos+1] == '=') { k = T_GE; two = 1; } else k = T_GT;
                    break;
                case '&':
                    if (lx->pos + 1 < lx->len && s[lx->pos+1] == '&') { k = T_AND; two = 1; } else { lex_error(lx, "單一 & 不合法，請用 &&"); return -1; }
                    break;
                case '|':
                    if (lx->pos + 1 < lx->len && s[lx->pos+1] == '|') { k = T_OR; two = 1; } else { lex_error(lx, "單一 | 不合法，請用 ||"); return -1; }
                    break;
                case ':': k = T_ARROW; break;
                default: break;
            }
            if (k != T_EOF) {
                Token t; memset(&t, 0, sizeof t); t.kind = k; t.line = startline; t.col = startcol;
                lx->pos += two ? 2 : 1; lx->col += two ? 2 : 1;
                lex_push(lx, t);
                continue;
            }
            (void)adv;
        }
        /* 多位元組標點 */
        if (c == 0xE3 && lx->pos + 2 < lx->len) {
            unsigned char b1 = (unsigned char)s[lx->pos+1], b2 = (unsigned char)s[lx->pos+2];
            TokKind k = T_EOF;
            if (b1 == 0x80 && b2 == 0x82) k = T_END;            /* 。 */
            else if (b1 == 0x80 && b2 == 0x88) k = T_LCALL;      /* 〈 */
            else if (b1 == 0x80 && b2 == 0x89) k = T_RCALL;      /* 〉 */
            else if (b1 == 0x80 && b2 == 0x90) k = T_LLIST;      /* 【 */
            else if (b1 == 0x80 && b2 == 0x91) k = T_RLIST;      /* 】 */
            else if (b1 == 0x80 && b2 == 0x81) k = T_COMMA;      /* 、 */
            else if (b1 == 0x80 && b2 == 0x8C) k = T_EOF;        /* 「 已在上面處理 */
            if (k != T_EOF) {
                Token t; memset(&t, 0, sizeof t); t.kind = k; t.line = startline; t.col = startcol;
                lx->pos += 3; lx->col += 1;
                lex_push(lx, t); continue;
            }
        }
        if (c == 0xE2 && lx->pos + 2 < lx->len) {
            unsigned char b1 = (unsigned char)s[lx->pos+1], b2 = (unsigned char)s[lx->pos+2];
            if (b1 == 0x86 && b2 == 0x92) { /* → */
                Token t; memset(&t, 0, sizeof t); t.kind = T_ARROW; t.line = startline; t.col = startcol;
                lx->pos += 3; lx->col += 1; lex_push(lx, t); continue;
            }
        }
        if (c == 0xEF && lx->pos + 2 < lx->len) {
            unsigned char b1 = (unsigned char)s[lx->pos+1], b2 = (unsigned char)s[lx->pos+2];
            if (b1 == 0xBC && b2 == 0x8C) { /* ， */
                Token t; memset(&t, 0, sizeof t); t.kind = T_COMMA; t.line = startline; t.col = startcol;
                lx->pos += 3; lx->col += 1; lex_push(lx, t); continue;
            }
            if (b1 == 0xBC && b2 == 0x9A) { /* ： */
                Token t; memset(&t, 0, sizeof t); t.kind = T_ARROW; t.line = startline; t.col = startcol;
                lx->pos += 3; lx->col += 1; lex_push(lx, t); continue;
            }
        }
        lex_error(lx, "不認識的字元（位元組 0x%02X）", c);
        return -1;
    }
    Token t; memset(&t, 0, sizeof t); t.kind = T_EOF; t.line = lx->line; t.col = lx->col;
    lex_push(lx, t);
    lx->toks[lx->ntoks - 1].line = lx->line;
    return 0;
}

/* ==========================================================================
 * 2. 執行期型別、AST、解釋器狀態
 * ======================================================================== */

typedef struct Expr Expr;
typedef struct Stmt Stmt;
typedef struct Block Block;
typedef struct Interp Interp;
typedef struct Obj Obj;
typedef struct Str Str;
typedef struct List List;
typedef struct Map Map;
typedef struct Env Env;
typedef struct Func Func;
typedef struct UiBind UiBind;

typedef enum {
    V_NULL, V_BOOL, V_INT, V_FLOAT, V_STR, V_LIST, V_MAP, V_FUNC, V_BUILTIN
} ValueType;

typedef struct Value {
    ValueType type;
    union {
        int b;
        long long i;
        double f;
        Str *s;
        List *list;
        Map *map;
        Func *fn;
        int builtin;
    } as;
} Value;

enum { O_STR = 1, O_LIST, O_MAP, O_ENV, O_FUNC };

struct Obj {
    Obj *next;
    unsigned char type;
    unsigned char mark;
    size_t bytes;
};

struct Str {
    Obj h;
    char *data;
    size_t len;
};

struct List {
    Obj h;
    Value *items;
    int len, cap;
};

struct Map {
    Obj h;
    Value *keys;
    Value *vals;
    int len, cap;
};

typedef struct Binding {
    const char *name;
    Value val;
    int is_const;
    struct Binding *next;
} Binding;

struct Env {
    Obj h;
    Env *parent;
    Binding *bindings;
};

struct Func {
    Obj h;
    const char *name;
    const char **params;
    int nparams;
    Block *body;
    Env *env;
};

/* 提供給 UI 引擎的 opaque 綁定：表達式或事件區塊 + 捕獲環境 */
struct UiBind {
    Expr *expr;
    Block *block;
    Env *env;
    int event_kind;   /* 0=button, 1=input, 2=checkbox */
};

/* ---- AST ---- */
typedef enum {
    E_NULL, E_BOOL, E_INT, E_FLOAT, E_STR, E_VAR, E_LIST, E_MAP, E_CALL, E_INDEX,
    E_UNARY, E_BINARY
} ExprKind;
typedef enum {
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_EQ, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE,
    OP_AND, OP_OR
} BinOp;
typedef enum { U_NEG, U_NOT } UnOp;

struct Expr {
    ExprKind kind;
    int line, col;
    union {
        int b;
        long long i;
        double f;
        char *s;
        struct { Expr **items; int count; } list;
        struct { Expr **keys; Expr **vals; int count; } map;
        struct { Expr *callee; Expr **args; int argc; } call;
        struct { Expr *obj, *index; } index;
        struct { UnOp op; Expr *operand; } unary;
        struct { BinOp op; Expr *left, *right; } binary;
    } as;
};

typedef enum {
    S_EXPR, S_LET, S_ASSIGN, S_SHOW, S_RETURN, S_IF, S_WHILE, S_FOREACH,
    S_BREAK, S_CONTINUE, S_FUNC, S_PAGE, S_WIDGET, S_LAYOUT_BEGIN, S_LAYOUT_END
} StmtKind;

struct Stmt {
    StmtKind kind;
    int line, col;
    int is_const;
    union {
        struct { char *name; Expr *value; } let;
        struct { Expr *target, *value; } assign;
        struct { Expr *value; } show;
        struct { Expr *value; } ret;
        struct { Expr *cond; Block *then_b, *else_b; } ifs;
        struct { Expr *cond; Block *body; } whiles;
        struct { char *var; Expr *iter; Block *body; } foreach;
        struct { char *name; char **params; int nparams; Block *body; } func;
        struct { Expr *title, *width, *height; } page;
        struct { int kind; Expr *value; Block *handler; } widget;
        struct { int kind; Expr *cond; } layout;
    } as;
};

struct Block {
    Stmt **stmts;
    int count, cap;
};

typedef struct ErrorFrame {
    jmp_buf buf;
    struct ErrorFrame *prev;
    int frame_count;
    int root_count;
    int eval_depth;
    int signal;
    Env *cur_env;
} ErrorFrame;

typedef int (*BuiltinFn)(Interp *, int argc, Value *argv, Value *out);

struct Interp {
    Env *global;
    Env *cur_env;
    Env **frames; int frame_count, frame_cap;
    Value *roots; int root_count, root_cap;
    int signal;                 /* 0=normal, 1=return, 2=break, 3=continue */
    Value ret_val;
    int expr_depth;
    int eval_depth;
    int cur_line, cur_col;
    ErrorFrame *err_frame;
    char err_msg[2048];
    int err_line, err_col;
    /* GC */
    Obj *objects;
    size_t gc_bytes, gc_threshold;
    /* runtime options */
    int ui_mode;
    UiPage *ui;
    UiNode *ui_stack[64];
    int ui_depth;
    UiCallbacks ui_cb;
    const char *source_path;
    const char *cur_file;       /* 目前執行中的 .和 檔（用於相對路徑 import 與 現在ファイル） */
    char *imported[256];
    int n_imported;
    char **script_args;
    int script_argc;
    /* 內嵌標準庫是不是已經載入 */
    int stdlib_loaded;
    int had_error;
};

/* ==========================================================================
 * 3. 語法分析（遞迴下降）
 * ======================================================================== */

typedef struct Parser {
    Token *toks;
    int ntoks, pos;
    char err[512];
    int failed;
} Parser;

static void p_error(Parser *p, const char *fmt, ...) {
    if (p->failed) return;
    char m[400]; va_list ap; va_start(ap, fmt); vsnprintf(m, sizeof m, fmt, ap); va_end(ap);
    Token *t = &p->toks[p->pos < p->ntoks ? p->pos : p->ntoks - 1];
    snprintf(p->err, sizeof p->err, "第 %d 行第 %d 列：%s", t->line, t->col, m);
    p->failed = 1;
}
static Token *p_cur(Parser *p) { return &p->toks[p->pos < p->ntoks ? p->pos : p->ntoks - 1]; }
static TokKind p_kind(Parser *p) { return p_cur(p)->kind; }
static int p_match(Parser *p, TokKind k) {
    if (p_kind(p) == k) { if (p->pos < p->ntoks - 1) p->pos++; return 1; }
    return 0;
}
static int p_expect(Parser *p, TokKind k, const char *what) {
    if (p->failed) return 0;
    if (p_kind(p) == k) { if (p->pos < p->ntoks - 1) p->pos++; return 1; }
    p_error(p, "需要「%s」", what);
    return 0;
}
static char *p_take_ident(Parser *p, const char *what) {
    if (p_kind(p) != T_IDENT) { p_error(p, "需要%s名稱", what); return NULL; }
    char *s = xstrdup(p_cur(p)->text);
    if (p->pos < p->ntoks - 1) p->pos++;
    return s;
}
/* 容忍「の 間」中間有空白；亦接受單一關鍵詞「の間」／「之间」 */
static int p_match_while_end(Parser *p) {
    if (p_match(p, T_WHILE_END)) return 1;
    if (p_kind(p) == T_IDENT && strcmp(p_cur(p)->text, "の") == 0 && p->pos + 1 < p->ntoks &&
        p->toks[p->pos + 1].kind == T_IDENT && strcmp(p->toks[p->pos + 1].text, "間") == 0) {
        p->pos += 2;
        return 1;
    }
    return 0;
}
static char *p_take_string(Parser *p) {
    if (p_kind(p) != T_STR) { p_error(p, "需要字串「...」"); return NULL; }
    char *s = xstrdup(p_cur(p)->text);
    if (p->pos < p->ntoks - 1) p->pos++;
    return s;
}

static Expr *new_expr(ExprKind k, int line, int col) {
    Expr *e = (Expr *)xcalloc(1, sizeof(Expr));
    e->kind = k; e->line = line; e->col = col; return e;
}
static Stmt *new_stmt(StmtKind k, int line, int col) {
    Stmt *s = (Stmt *)xcalloc(1, sizeof(Stmt));
    s->kind = k; s->line = line; s->col = col; return s;
}
static void block_add(Block *b, Stmt *s) {
    if (b->count == b->cap) {
        b->cap = b->cap ? b->cap * 2 : 8;
        b->stmts = (Stmt **)xrealloc(b->stmts, (size_t)b->cap * sizeof(Stmt *));
    }
    b->stmts[b->count++] = s;
}

static Expr *parse_expr(Parser *p);
static Block *parse_block(Parser *p, int stop_at_else);

/* 解析以 close 結尾的表達式清單（允許空、允許尾逗號） */
static void parse_expr_vec(Parser *p, TokKind close, const char *close_name, Expr ***out, int *count) {
    int n = 0, cap = 0; Expr **arr = NULL;
    *out = NULL; *count = 0;
    if (p->failed) return;
    while (p_kind(p) != close && p_kind(p) != T_EOF && !p->failed) {
        Expr *e = parse_expr(p);
        if (!e) break;
        if (n == cap) { cap = cap ? cap * 2 : 4; arr = (Expr **)xrealloc(arr, (size_t)cap * sizeof(Expr *)); }
        arr[n++] = e;
        if (p_match(p, T_COMMA)) continue;
        break;
    }
    if (!p_expect(p, close, close_name)) return;
    *out = arr; *count = n;
}

static Expr *parse_primary(Parser *p) {
    Token *t = p_cur(p);
    if (p->failed) return NULL;
    switch (t->kind) {
        case T_NUM: { Expr *e = new_expr(E_INT, t->line, t->col); e->as.i = t->ival; p->pos++; return e; }
        case T_FLOAT: { Expr *e = new_expr(E_FLOAT, t->line, t->col); e->as.f = t->fval; p->pos++; return e; }
        case T_STR: { Expr *e = new_expr(E_STR, t->line, t->col); e->as.s = xstrdup(t->text); p->pos++; return e; }
        case T_TRUE: { Expr *e = new_expr(E_BOOL, t->line, t->col); e->as.b = 1; p->pos++; return e; }
        case T_FALSE: { Expr *e = new_expr(E_BOOL, t->line, t->col); e->as.b = 0; p->pos++; return e; }
        case T_NULL: { Expr *e = new_expr(E_NULL, t->line, t->col); p->pos++; return e; }
        case T_IDENT: { Expr *e = new_expr(E_VAR, t->line, t->col); e->as.s = xstrdup(t->text); p->pos++; return e; }
        case T_LPAREN: {
            p->pos++;
            Expr *e = parse_expr(p);
            if (!p_expect(p, T_RPAREN, ")")) return e;
            return e;
        }
        case T_LLIST: {
            p->pos++;
            Expr *e = new_expr(E_LIST, t->line, t->col);
            parse_expr_vec(p, T_RLIST, "】", &e->as.list.items, &e->as.list.count);
            return e;
        }
        case T_DICT: {
            p->pos++;
            if (!p_expect(p, T_LLIST, "【")) return NULL;
            Expr *e = new_expr(E_MAP, t->line, t->col);
            int cap = 0;
            while (p_kind(p) != T_RLIST && p_kind(p) != T_EOF && !p->failed) {
                Expr *k = parse_expr(p);
                if (!p_expect(p, T_ARROW, "→")) return e;
                Expr *v = parse_expr(p);
                if (e->as.map.count == cap) {
                    cap = cap ? cap * 2 : 4;
                    e->as.map.keys = (Expr **)xrealloc(e->as.map.keys, (size_t)cap * sizeof(Expr *));
                    e->as.map.vals = (Expr **)xrealloc(e->as.map.vals, (size_t)cap * sizeof(Expr *));
                }
                e->as.map.keys[e->as.map.count] = k;
                e->as.map.vals[e->as.map.count] = v;
                e->as.map.count++;
                if (p_match(p, T_COMMA)) continue;
                break;
            }
            if (!p_expect(p, T_RLIST, "】")) return e;
            return e;
        }
        default:
            p_error(p, "此處需要表達式");
            return NULL;
    }
}

static Expr *parse_postfix(Parser *p) {
    Expr *e = parse_primary(p);
    while (!p->failed && e) {
        if (p_kind(p) == T_LCALL) {
            Token *t = p_cur(p); p->pos++;
            Expr *c = new_expr(E_CALL, t->line, t->col);
            c->as.call.callee = e;
            parse_expr_vec(p, T_RCALL, "〉", &c->as.call.args, &c->as.call.argc);
            e = c;
        } else if (p_kind(p) == T_LBRACKET) {
            Token *t = p_cur(p); p->pos++;
            Expr *ix = new_expr(E_INDEX, t->line, t->col);
            ix->as.index.obj = e;
            ix->as.index.index = parse_expr(p);
            if (!p_expect(p, T_RBRACKET, "]")) return ix;
            e = ix;
        } else if (p_kind(p) == T_LLIST) {
            /* 也允許 m【「key」】 這種和風索引 */
            Token *t = p_cur(p); p->pos++;
            Expr *ix = new_expr(E_INDEX, t->line, t->col);
            ix->as.index.obj = e;
            ix->as.index.index = parse_expr(p);
            if (!p_expect(p, T_RLIST, "】")) return ix;
            e = ix;
        } else break;
    }
    return e;
}

static Expr *parse_unary(Parser *p) {
    Token *t = p_cur(p);
    if (t->kind == T_MINUS || t->kind == T_BANG) {
        p->pos++;
        Expr *e = new_expr(E_UNARY, t->line, t->col);
        e->as.unary.op = (t->kind == T_MINUS) ? U_NEG : U_NOT;
        e->as.unary.operand = parse_unary(p);
        return e;
    }
    if (t->kind == T_PLUS) { p->pos++; return parse_unary(p); }
    return parse_postfix(p);
}
static Expr *parse_mul(Parser *p) {
    Expr *l = parse_unary(p);
    while (!p->failed && (p_kind(p) == T_STAR || p_kind(p) == T_SLASH || p_kind(p) == T_PERCENT)) {
        Token *t = p_cur(p); p->pos++;
        Expr *e = new_expr(E_BINARY, t->line, t->col);
        e->as.binary.op = (t->kind == T_STAR) ? OP_MUL : (t->kind == T_SLASH ? OP_DIV : OP_MOD);
        e->as.binary.left = l; e->as.binary.right = parse_unary(p); l = e;
    }
    return l;
}
static Expr *parse_add(Parser *p) {
    Expr *l = parse_mul(p);
    while (!p->failed && (p_kind(p) == T_PLUS || p_kind(p) == T_MINUS)) {
        Token *t = p_cur(p); p->pos++;
        Expr *e = new_expr(E_BINARY, t->line, t->col);
        e->as.binary.op = (t->kind == T_PLUS) ? OP_ADD : OP_SUB;
        e->as.binary.left = l; e->as.binary.right = parse_mul(p); l = e;
    }
    return l;
}
static Expr *parse_cmp(Parser *p) {
    Expr *l = parse_add(p);
    while (!p->failed && (p_kind(p) == T_LT || p_kind(p) == T_LE || p_kind(p) == T_GT || p_kind(p) == T_GE)) {
        Token *t = p_cur(p); p->pos++;
        Expr *e = new_expr(E_BINARY, t->line, t->col);
        e->as.binary.op = (t->kind == T_LT) ? OP_LT : (t->kind == T_LE ? OP_LE : (t->kind == T_GT ? OP_GT : OP_GE));
        e->as.binary.left = l; e->as.binary.right = parse_add(p); l = e;
    }
    return l;
}
static Expr *parse_eq(Parser *p) {
    Expr *l = parse_cmp(p);
    while (!p->failed && (p_kind(p) == T_EQ || p_kind(p) == T_NE)) {
        Token *t = p_cur(p); p->pos++;
        Expr *e = new_expr(E_BINARY, t->line, t->col);
        e->as.binary.op = (t->kind == T_EQ) ? OP_EQ : OP_NE;
        e->as.binary.left = l; e->as.binary.right = parse_cmp(p); l = e;
    }
    return l;
}
static Expr *parse_and(Parser *p) {
    Expr *l = parse_eq(p);
    while (!p->failed && p_kind(p) == T_AND) {
        Token *t = p_cur(p); p->pos++;
        Expr *e = new_expr(E_BINARY, t->line, t->col);
        e->as.binary.op = OP_AND; e->as.binary.left = l; e->as.binary.right = parse_eq(p); l = e;
    }
    return l;
}
static Expr *parse_expr(Parser *p) {
    Expr *l = parse_and(p);
    while (!p->failed && p_kind(p) == T_OR) {
        Token *t = p_cur(p); p->pos++;
        Expr *e = new_expr(E_BINARY, t->line, t->col);
        e->as.binary.op = OP_OR; e->as.binary.left = l; e->as.binary.right = parse_and(p); l = e;
    }
    return l;
}

static int widget_kind_from_token(TokKind k) {
    switch (k) {
        case T_H1: return UI_HEADING;
        case T_H2: return UI_SUBHEADING;
        case T_PARA: return UI_PARAGRAPH;
        case T_LABEL: return UI_TEXT;
        case T_BUTTON: return UI_BUTTON;
        case T_INPUT: return UI_INPUT;
        case T_CHECK: return UI_CHECKBOX;
        case T_PROGRESS: return UI_PROGRESS;
        case T_DIVIDER: return UI_DIVIDER;
        case T_SPACER: return UI_SPACER;
        default: return -1;
    }
}

static Stmt *parse_widget(Parser *p, TokKind wk) {
    Token *t = p_cur(p);
    int kind = widget_kind_from_token(wk);
    p->pos++;
    Stmt *s = new_stmt(S_WIDGET, t->line, t->col);
    s->as.widget.kind = kind;
    s->as.widget.value = NULL;
    s->as.widget.handler = NULL;
    if (p_kind(p) != T_WO) {
        s->as.widget.value = parse_expr(p);
        if (p->failed) return s;
    }
    if (!p_expect(p, T_WO, "を")) return s;
    if (!p_expect(p, T_PLACE, "置く")) return s;
    if ((kind == UI_HEADING || kind == UI_SUBHEADING || kind == UI_PARAGRAPH ||
         kind == UI_TEXT || kind == UI_BUTTON || kind == UI_INPUT || kind == UI_CHECKBOX ||
         kind == UI_PROGRESS) && !s->as.widget.value) {
        p_error(p, "這個元件需要內容表達式");
        return s;
    }
    if (p_kind(p) == T_ONCLICK || p_kind(p) == T_ONCHANGE) {
        TokKind ev = p_kind(p);
        if (ev == T_ONCLICK && kind != UI_BUTTON) {
            p_error(p, "只有「ボタン」可以用「押されたら」");
            return s;
        }
        if (ev == T_ONCHANGE && kind != UI_INPUT && kind != UI_CHECKBOX) {
            p_error(p, "只有「入力」或「切替」可以用「変えられたら」");
            return s;
        }
        p->pos++;
        s->as.widget.handler = parse_block(p, 0);
        if (!p_expect(p, T_ENDKW, "終わり")) return s;
        if (!p_expect(p, T_END, "。")) return s;
        return s;
    }
    if (!p_expect(p, T_END, "。")) return s;
    return s;
}

static Stmt *parse_stmt(Parser *p) {
    Token *t = p_cur(p);
    if (p->failed) return NULL;
    switch (t->kind) {
        case T_LET:
        case T_CONST: {
            p->pos++;
            Stmt *s = new_stmt(S_LET, t->line, t->col);
            s->is_const = (t->kind == T_CONST);
            s->as.let.name = p_take_ident(p, "變數");
            if (p->failed) return s;
            if (!p_expect(p, T_HA, "は")) return s;
            s->as.let.value = parse_expr(p);
            if (!p_expect(p, T_END, "。")) return s;
            return s;
        }
        case T_FN: {
            p->pos++;
            Stmt *s = new_stmt(S_FUNC, t->line, t->col);
            s->as.func.name = p_take_ident(p, "函式");
            if (p->failed) return s;
            if (p_match(p, T_LCALL)) {
                int cap = 0;
                while (p_kind(p) != T_RCALL && p_kind(p) != T_EOF && !p->failed) {
                    char *nm = p_take_ident(p, "參數");
                    if (!nm) return s;
                    if (s->as.func.nparams == cap) {
                        cap = cap ? cap * 2 : 4;
                        s->as.func.params = (char **)xrealloc(s->as.func.params, (size_t)cap * sizeof(char *));
                    }
                    s->as.func.params[s->as.func.nparams++] = nm;
                    if (p_match(p, T_COMMA)) continue;
                    break;
                }
                if (!p_expect(p, T_RCALL, "〉")) return s;
            }
            if (!p_expect(p, T_HA, "は")) return s;
            s->as.func.body = parse_block(p, 0);
            if (!p_expect(p, T_ENDKW, "終わり")) return s;
            if (!p_expect(p, T_END, "。")) return s;
            return s;
        }
        case T_IF: {
            p->pos++;
            Stmt *s = new_stmt(S_IF, t->line, t->col);
            s->as.ifs.cond = parse_expr(p);
            if (!p_expect(p, T_THEN, "ならば")) return s;
            s->as.ifs.then_b = parse_block(p, 1);
            if (p_match(p, T_ELSE)) {
                s->as.ifs.else_b = parse_block(p, 0);
            }
            if (!p_expect(p, T_ENDKW, "終わり")) return s;
            if (!p_expect(p, T_END, "。")) return s;
            return s;
        }
        case T_WHILE: {
            p->pos++;
            Stmt *s = new_stmt(S_WHILE, t->line, t->col);
            s->as.whiles.cond = parse_expr(p);
            if (!p_match_while_end(p)) { p_error(p, "需要「の間」或「の 間」"); return s; }
            s->as.whiles.body = parse_block(p, 0);
            if (!p_expect(p, T_ENDKW, "終わり")) return s;
            if (!p_expect(p, T_END, "。")) return s;
            return s;
        }
        case T_EACH: {
            p->pos++;
            Stmt *s = new_stmt(S_FOREACH, t->line, t->col);
            s->as.foreach.var = p_take_ident(p, "迴圈變數");
            if (!p_expect(p, T_WO, "を")) return s;
            s->as.foreach.iter = parse_expr(p);
            if (!p_expect(p, T_ABOUT, "について")) return s;
            s->as.foreach.body = parse_block(p, 0);
            if (!p_expect(p, T_ENDKW, "終わり")) return s;
            if (!p_expect(p, T_END, "。")) return s;
            return s;
        }
        case T_BREAK: {
            p->pos++;
            Stmt *s = new_stmt(S_BREAK, t->line, t->col);
            if (!p_expect(p, T_END, "。")) return s;
            return s;
        }
        case T_CONTINUE: {
            p->pos++;
            Stmt *s = new_stmt(S_CONTINUE, t->line, t->col);
            if (!p_expect(p, T_END, "。")) return s;
            return s;
        }
        case T_RET: {
            p->pos++;
            Stmt *s = new_stmt(S_RETURN, t->line, t->col);
            s->as.ret.value = NULL;
            if (!p_expect(p, T_END, "。")) return s;
            return s;
        }
        case T_PAGE: {
            p->pos++;
            Stmt *s = new_stmt(S_PAGE, t->line, t->col);
            s->as.page.title = parse_expr(p);
            if (!p_expect(p, T_WO, "を")) return s;
            if (!p_expect(p, T_OPEN, "開く")) return s;
            while (!p->failed && (p_kind(p) == T_WIDTH || p_kind(p) == T_HEIGHT)) {
                if (p_kind(p) == T_WIDTH) {
                    p->pos++;
                    s->as.page.width = parse_expr(p);
                } else {
                    p->pos++;
                    s->as.page.height = parse_expr(p);
                }
            }
            if (!p_expect(p, T_END, "。")) return s;
            return s;
        }
        case T_COND: {
            p->pos++;
            Expr *cond = NULL;
            if (p_match(p, T_LCALL)) {
                cond = parse_expr(p);
                if (!p_expect(p, T_RCALL, "〉")) return NULL;
            }
            if (!p_expect(p, T_WO, "を")) return NULL;
            if (p_match(p, T_BEGIN)) {
                Stmt *s = new_stmt(S_LAYOUT_BEGIN, t->line, t->col);
                s->as.layout.kind = UI_COND;
                s->as.layout.cond = cond;
                if (!p_expect(p, T_END, "。")) return s;
                return s;
            } else if (p_kind(p) == T_IDENT && (strcmp(p_cur(p)->text, "閉じる") == 0 ||
                       strcmp(p_cur(p)->text, "关闭") == 0 || strcmp(p_cur(p)->text, "關閉") == 0)) {
                if (cond) { p_error(p, "關閉「条件組」時不能帶條件"); return NULL; }
                p->pos++;
                Stmt *s = new_stmt(S_LAYOUT_END, t->line, t->col);
                s->as.layout.kind = UI_COND;
                if (!p_expect(p, T_END, "。")) return s;
                return s;
            } else {
                p_error(p, "需要「始める」或「閉じる」");
                return NULL;
            }
        }
        case T_VBOX:
        case T_HBOX:
        case T_CARD: {
            int kind = (p_kind(p) == T_VBOX) ? UI_VBOX : (p_kind(p) == T_HBOX ? UI_HBOX : UI_CARD);
            p->pos++;
            if (!p_expect(p, T_WO, "を")) return NULL;
            if (p_match(p, T_BEGIN)) {
                Stmt *s = new_stmt(S_LAYOUT_BEGIN, t->line, t->col);
                s->as.layout.kind = kind;
                if (!p_expect(p, T_END, "。")) return s;
                return s;
            } else if (p_kind(p) == T_IDENT && (strcmp(p_cur(p)->text, "閉じる") == 0 ||
                       strcmp(p_cur(p)->text, "关闭") == 0 || strcmp(p_cur(p)->text, "關閉") == 0)) {
                p->pos++;
                Stmt *s = new_stmt(S_LAYOUT_END, t->line, t->col);
                s->as.layout.kind = kind;
                if (!p_expect(p, T_END, "。")) return s;
                return s;
            } else {
                p_error(p, "需要「始める」或「閉じる」");
                return NULL;
            }
        }
        default: break;
    }
    int wk = widget_kind_from_token(t->kind);
    if (wk >= 0) return parse_widget(p, t->kind);

    /* 表達式開頭的語句：expr。／expr を 表示せよ。／expr を 返せ。／lvalue に expr を 入れよ。 */
    Expr *e = parse_expr(p);
    if (p->failed || !e) return NULL;
    if (p_kind(p) == T_WO) {
        p->pos++;
        if (p_kind(p) == T_SHOW) {
            p->pos++;
            Stmt *s = new_stmt(S_SHOW, e->line, e->col);
            s->as.show.value = e;
            if (!p_expect(p, T_END, "。")) return s;
            return s;
        }
        if (p_kind(p) == T_RET) {
            p->pos++;
            Stmt *s = new_stmt(S_RETURN, e->line, e->col);
            s->as.ret.value = e;
            if (!p_expect(p, T_END, "。")) return s;
            return s;
        }
        p_error(p, "「を」之後需要「表示せよ」或「返せ」");
        return NULL;
    }
    if (p_kind(p) == T_NI) {
        p->pos++;
        Stmt *s = new_stmt(S_ASSIGN, e->line, e->col);
        s->as.assign.target = e;
        s->as.assign.value = parse_expr(p);
        if (p->failed) return s;
        if (!p_expect(p, T_WO, "を")) return s;
        if (!p_expect(p, T_PUT, "入れよ")) return s;
        if (!p_expect(p, T_END, "。")) return s;
        if (e->kind != E_VAR && e->kind != E_INDEX) {
            p_error(p, "賦值目標必須是變數或索引");
            return s;
        }
        return s;
    }
    if (p_kind(p) == T_END) {
        p->pos++;
        Stmt *s = new_stmt(S_EXPR, e->line, e->col);
        s->as.show.value = e; /* 共用 value 欄位；S_EXPR 只讀那個表達式 */
        return s;
    }
    p_error(p, "語句未結束；需要「。」、「を」或「に」");
    return NULL;
}

static Block *parse_block(Parser *p, int stop_at_else) {
    Block *b = (Block *)xcalloc(1, sizeof(Block));
    int start_line = p_cur(p)->line;
    while (!p->failed) {
        TokKind k = p_kind(p);
        if (k == T_EOF) { p_error(p, "區塊未結束，缺少「終わり。」（此區塊自第 %d 行開始）", start_line); break; }
        if (k == T_ENDKW) break;
        if (stop_at_else && k == T_ELSE) break;
        Stmt *s = parse_stmt(p);
        if (p->failed) break;
        if (!s) break;
        block_add(b, s);
    }
    return b;
}

static Block *parse_program(Parser *p) {
    Block *b = (Block *)xcalloc(1, sizeof(Block));
    while (!p->failed && p_kind(p) != T_EOF) {
        Stmt *s = parse_stmt(p);
        if (p->failed) break;
        if (!s) break;
        block_add(b, s);
    }
    return b;
}

/* ==========================================================================
 * 4. 執行期：GC、環境、值
 * ======================================================================== */

static void rt_error(Interp *it, int line, int col, const char *fmt, ...) {
    char m[1600]; va_list ap; va_start(ap, fmt); vsnprintf(m, sizeof m, fmt, ap); va_end(ap);
    if (line <= 0) { line = it->cur_line; col = it->cur_col; }
    it->err_line = line; it->err_col = col;
    snprintf(it->err_msg, sizeof it->err_msg, "第 %d 行第 %d 列：%s", line, col, m);
    it->had_error = 1;
    if (it->err_frame) longjmp(it->err_frame->buf, 1);
    fprintf(stderr, "和華: %s\n", it->err_msg);
    exit(1);
}

static Obj *obj_new(Interp *it, size_t size, int type) {
    Obj *o = (Obj *)xcalloc(1, size);
    o->type = (unsigned char)type;
    o->next = it->objects;
    it->objects = o;
    o->bytes = size;
    it->gc_bytes += size;
    return o;
}

static Str *str_new_len(Interp *it, const char *s, size_t n) {
    Str *r = (Str *)obj_new(it, sizeof(Str), O_STR);
    r->data = (char *)xmalloc(n + 1);
    memcpy(r->data, s, n); r->data[n] = 0;
    r->len = n;
    r->h.bytes += n + 1;
    it->gc_bytes += n + 1;
    return r;
}
static Str *str_new(Interp *it, const char *s) { return str_new_len(it, s, strlen(s)); }
static Value v_null(void) { Value v; memset(&v, 0, sizeof v); v.type = V_NULL; return v; }
static Value v_bool(int b) { Value v = v_null(); v.type = V_BOOL; v.as.b = b ? 1 : 0; return v; }
static Value v_int(long long i) { Value v = v_null(); v.type = V_INT; v.as.i = i; return v; }
static Value v_float(double f) { Value v = v_null(); v.type = V_FLOAT; v.as.f = f; return v; }
static Value v_str(Interp *it, const char *s) { Value v = v_null(); v.type = V_STR; v.as.s = str_new(it, s); return v; }
static Value v_str_len(Interp *it, const char *s, size_t n) { Value v = v_null(); v.type = V_STR; v.as.s = str_new_len(it, s, n); return v; }
static Value v_str_take(Interp *it, char *s) { Value v = v_null(); v.type = V_STR; v.as.s = str_new(it, s); free(s); return v; }
static Value v_builtin(int id) { Value v = v_null(); v.type = V_BUILTIN; v.as.builtin = id; return v; }
static Value v_func(Func *f) { Value v = v_null(); v.type = V_FUNC; v.as.fn = f; return v; }

static List *list_new(Interp *it) {
    List *l = (List *)obj_new(it, sizeof(List), O_LIST);
    return l;
}
static void list_reserve(Interp *it, List *l, int need) {
    if (need <= l->cap) return;
    int nc = l->cap ? l->cap : 4;
    while (nc < need) nc *= 2;
    l->items = (Value *)xrealloc(l->items, (size_t)nc * sizeof(Value));
    size_t added = (size_t)(nc - l->cap) * sizeof(Value);
    l->h.bytes += added; it->gc_bytes += added;
    l->cap = nc;
}
static void list_push(Interp *it, List *l, Value v) {
    list_reserve(it, l, l->len + 1);
    l->items[l->len++] = v;
}
static Value v_list(Interp *it, List *l) { Value v = v_null(); v.type = V_LIST; v.as.list = l; return v; }

static Map *map_new(Interp *it) { return (Map *)obj_new(it, sizeof(Map), O_MAP); }
static void map_reserve(Interp *it, Map *m, int need) {
    if (need <= m->cap) return;
    int nc = m->cap ? m->cap : 4;
    while (nc < need) nc *= 2;
    m->keys = (Value *)xrealloc(m->keys, (size_t)nc * sizeof(Value));
    m->vals = (Value *)xrealloc(m->vals, (size_t)nc * sizeof(Value));
    size_t added = (size_t)(nc - m->cap) * sizeof(Value) * 2;
    m->h.bytes += added; it->gc_bytes += added;
    m->cap = nc;
}
static Value v_map(Interp *it, Map *m) { Value v = v_null(); v.type = V_MAP; v.as.map = m; return v; }

static int value_equal(Value a, Value b);

static int map_find(Map *m, Value key) {
    for (int i = 0; i < m->len; i++) if (value_equal(m->keys[i], key)) return i;
    return -1;
}
static void map_set(Interp *it, Map *m, Value key, Value val) {
    int idx = map_find(m, key);
    if (idx >= 0) { m->vals[idx] = val; return; }
    map_reserve(it, m, m->len + 1);
    m->keys[m->len] = key; m->vals[m->len] = val; m->len++;
}
static int map_delete(Map *m, Value key) {
    int idx = map_find(m, key);
    if (idx < 0) return 0;
    for (int i = idx; i + 1 < m->len; i++) { m->keys[i] = m->keys[i+1]; m->vals[i] = m->vals[i+1]; }
    m->len--;
    return 1;
}

static int value_is_number(Value v) { return v.type == V_INT || v.type == V_FLOAT; }
static double value_num(Value v) { return v.type == V_INT ? (double)v.as.i : (v.type == V_FLOAT ? v.as.f : 0.0); }
static int value_truthy(Value v) {
    switch (v.type) {
        case V_NULL: return 0;
        case V_BOOL: return v.as.b != 0;
        case V_INT: return v.as.i != 0;
        case V_FLOAT: return v.as.f != 0.0;
        case V_STR: return v.as.s->len != 0;
        case V_LIST: return v.as.list->len != 0;
        case V_MAP: return v.as.map->len != 0;
        default: return 1;
    }
}

static int value_equal(Value a, Value b) {
    if (a.type == b.type) {
        switch (a.type) {
            case V_NULL: return 1;
            case V_BOOL: return a.as.b == b.as.b;
            case V_INT: return a.as.i == b.as.i;
            case V_FLOAT: return a.as.f == b.as.f;
            case V_STR: return a.as.s->len == b.as.s->len && memcmp(a.as.s->data, b.as.s->data, a.as.s->len) == 0;
            case V_LIST: {
                List *x = a.as.list, *y = b.as.list;
                if (x->len != y->len) return 0;
                for (int i = 0; i < x->len; i++) if (!value_equal(x->items[i], y->items[i])) return 0;
                return 1;
            }
            case V_MAP: {
                Map *x = a.as.map, *y = b.as.map;
                if (x->len != y->len) return 0;
                for (int i = 0; i < x->len; i++) {
                    int j = map_find(y, x->keys[i]);
                    if (j < 0 || !value_equal(x->vals[i], y->vals[j])) return 0;
                }
                return 1;
            }
            case V_FUNC: return a.as.fn == b.as.fn;
            case V_BUILTIN: return a.as.builtin == b.as.builtin;
        }
    }
    if (value_is_number(a) && value_is_number(b)) {
        if (a.type == V_INT && b.type == V_INT) return a.as.i == b.as.i;
        return value_num(a) == value_num(b);
    }
    return 0;
}

static void value_format(Interp *it, Buf *b, Value v, int repr);
static Value value_to_str(Interp *it, Value v, int repr) {
    Buf b; buf_init(&b);
    value_format(it, &b, v, repr);
    Value out = v_str_len(it, b.p ? b.p : "", b.len);
    buf_free(&b);
    return out;
}
static void value_format(Interp *it, Buf *b, Value v, int repr) {
    (void)it;
    switch (v.type) {
        case V_NULL: buf_puts(b, "無"); break;
        case V_BOOL: buf_puts(b, v.as.b ? "真" : "偽"); break;
        case V_INT: buf_put_int(b, v.as.i); break;
        case V_FLOAT: buf_put_double(b, v.as.f); break;
        case V_STR:
            if (repr) {
                buf_puts(b, "「");
                buf_putn(b, v.as.s->data, v.as.s->len);
                buf_puts(b, "」");
            } else buf_putn(b, v.as.s->data, v.as.s->len);
            break;
        case V_LIST: {
            buf_puts(b, "【");
            for (int i = 0; i < v.as.list->len; i++) {
                if (i) buf_puts(b, "、");
                value_format(it, b, v.as.list->items[i], 1);
            }
            buf_puts(b, "】");
            break;
        }
        case V_MAP: {
            buf_puts(b, "辞【");
            for (int i = 0; i < v.as.map->len; i++) {
                if (i) buf_puts(b, "、");
                value_format(it, b, v.as.map->keys[i], 1);
                buf_puts(b, "→");
                value_format(it, b, v.as.map->vals[i], 1);
            }
            buf_puts(b, "】");
            break;
        }
        case V_FUNC: buf_puts(b, "<関数 "); buf_puts(b, v.as.fn->name ? v.as.fn->name : "無名"); buf_putc(b, '>'); break;
        case V_BUILTIN: buf_puts(b, "<内建関数>"); break;
    }
}

/* ---- 環境 ---- */
static Env *env_new(Interp *it, Env *parent) {
    Env *e = (Env *)obj_new(it, sizeof(Env), O_ENV);
    e->parent = parent;
    return e;
}
static Binding *env_lookup(Env *e, const char *name) {
    for (; e; e = e->parent) {
        for (Binding *b = e->bindings; b; b = b->next)
            if (strcmp(b->name, name) == 0) return b;
    }
    return NULL;
}
static void env_define(Interp *it, Env *e, const char *name, Value v, int is_const) {
    Binding *b = (Binding *)xmalloc(sizeof(Binding));
    b->name = name; b->val = v; b->is_const = is_const;
    b->next = e->bindings; e->bindings = b;
    e->h.bytes += sizeof(Binding); it->gc_bytes += sizeof(Binding);
}
static int env_set(Env *e, const char *name, Value v, int *was_const) {
    for (; e; e = e->parent) {
        for (Binding *b = e->bindings; b; b = b->next) {
            if (strcmp(b->name, name) == 0) {
                if (b->is_const) { if (was_const) *was_const = 1; return 0; }
                b->val = v; return 1;
            }
        }
    }
    return 0;
}
static int env_has(Env *e, const char *name) { return env_lookup(e, name) != NULL; }

static void frame_push(Interp *it, Env *e) {
    if (it->frame_count == it->frame_cap) {
        it->frame_cap = it->frame_cap ? it->frame_cap * 2 : 32;
        it->frames = (Env **)xrealloc(it->frames, (size_t)it->frame_cap * sizeof(Env *));
    }
    it->frames[it->frame_count++] = e;
}
static void frame_pop(Interp *it) { if (it->frame_count > 0) it->frame_count--; }
static void root_push(Interp *it, Value v) {
    if (it->root_count == it->root_cap) {
        it->root_cap = it->root_cap ? it->root_cap * 2 : 16;
        it->roots = (Value *)xrealloc(it->roots, (size_t)it->root_cap * sizeof(Value));
    }
    it->roots[it->root_count++] = v;
}
static void root_pop(Interp *it) { if (it->root_count > 0) it->root_count--; }

/* ---- GC ---- */
static void gc_mark_env(Env *e);
static void gc_mark_value(Value v) {
    switch (v.type) {
        case V_STR: if (v.as.s) { Env *tmp = NULL; (void)tmp; Obj *o = &v.as.s->h; if (!o->mark) { o->mark = 1; } } break;
        case V_LIST: if (v.as.list) { Obj *o = &v.as.list->h; if (!o->mark) { o->mark = 1; for (int i = 0; i < v.as.list->len; i++) gc_mark_value(v.as.list->items[i]); } } break;
        case V_MAP: if (v.as.map) { Obj *o = &v.as.map->h; if (!o->mark) { o->mark = 1; for (int i = 0; i < v.as.map->len; i++) { gc_mark_value(v.as.map->keys[i]); gc_mark_value(v.as.map->vals[i]); } } } break;
        case V_FUNC: if (v.as.fn) { Obj *o = &v.as.fn->h; if (!o->mark) { o->mark = 1; gc_mark_env(v.as.fn->env); } } break;
        default: break;
    }
}
static void gc_mark_env(Env *e) {
    if (!e) return;
    Obj *o = &e->h;
    if (o->mark) return;
    o->mark = 1;
    gc_mark_env(e->parent);
    for (Binding *b = e->bindings; b; b = b->next) gc_mark_value(b->val);
}
static void gc_mark_ui_node(UiNode *n) {
    if (!n) return;
    if (n->expr) { UiBind *b = (UiBind *)n->expr; if (b->env) gc_mark_env(b->env); }
    if (n->handler) { UiBind *b = (UiBind *)n->handler; if (b->env) gc_mark_env(b->env); }
    for (int i = 0; i < n->child_count; i++) gc_mark_ui_node(n->children[i]);
}
static void gc_collect(Interp *it) {
    gc_mark_env(it->global);
    for (int i = 0; i < it->frame_count; i++) gc_mark_env(it->frames[i]);
    for (int i = 0; i < it->root_count; i++) gc_mark_value(it->roots[i]);
    gc_mark_value(it->ret_val);
    if (it->ui) gc_mark_ui_node(it->ui->root);
    Obj **pp = &it->objects;
    while (*pp) {
        Obj *o = *pp;
        if (!o->mark) {
            *pp = o->next;
            switch (o->type) {
                case O_STR: { Str *s = (Str *)o; free(s->data); break; }
                case O_LIST: { List *l = (List *)o; free(l->items); break; }
                case O_MAP: { Map *m = (Map *)o; free(m->keys); free(m->vals); break; }
                case O_ENV: {
                    Env *e = (Env *)o; Binding *b = e->bindings;
                    while (b) { Binding *nx = b->next; free(b); b = nx; }
                    break;
                }
                default: break;
            }
            free(o);
        } else {
            o->mark = 0;
            pp = &o->next;
        }
    }
    size_t total = 0;
    for (Obj *o = it->objects; o; o = o->next) total += o->bytes;
    it->gc_bytes = total;
    it->gc_threshold = total * 2 + 8 * 1024 * 1024;
}
static void maybe_gc(Interp *it) {
    if (it->expr_depth == 0 && it->gc_bytes > it->gc_threshold) gc_collect(it);
}

/* ==========================================================================
 * 5. 求值與語句執行
 * ======================================================================== */

static int builtin_lookup(const char *name);
static int call_builtin(Interp *it, int id, int argc, Value *argv, Value *out);
static void exec_block(Interp *it, Block *b, Env *env);

static int value_to_index(Interp *it, Value v, const char *what) {
    if (v.type != V_INT) rt_error(it, it->cur_line, it->cur_col, "%s 必須是整數", what);
    return (int)v.as.i;
}
static double want_number(Interp *it, Value v, const char *what) {
    if (v.type != V_INT && v.type != V_FLOAT) rt_error(it, it->cur_line, it->cur_col, "%s 必須是數字", what);
    return value_num(v);
}
static long long want_int(Interp *it, Value v, const char *what) {
    if (v.type != V_INT) rt_error(it, it->cur_line, it->cur_col, "%s 必須是整數", what);
    return v.as.i;
}
static const char *want_str(Interp *it, Value v, const char *what) {
    if (v.type != V_STR) rt_error(it, it->cur_line, it->cur_col, "%s 必須是字串", what);
    return v.as.s->data;
}

static int key_is_valid(Value k) {
    return k.type == V_STR || k.type == V_INT || k.type == V_FLOAT || k.type == V_BOOL || k.type == V_NULL;
}

static Value eval_expr(Interp *it, Expr *e) {
    Value out = v_null();
    if (!e) return out;
    it->expr_depth++;
    it->cur_line = e->line; it->cur_col = e->col;
    switch (e->kind) {
        case E_NULL: out = v_null(); break;
        case E_BOOL: out = v_bool(e->as.b); break;
        case E_INT: out = v_int(e->as.i); break;
        case E_FLOAT: out = v_float(e->as.f); break;
        case E_STR: out = v_str(it, e->as.s); break;
        case E_VAR: {
            Binding *b = env_lookup(it->cur_env ? it->cur_env : it->global, e->as.s);
            if (!b) {
                int id = builtin_lookup(e->as.s);
                if (id >= 0) out = v_builtin(id);
                else rt_error(it, e->line, e->col, "變數「%s」不存在", e->as.s);
            } else out = b->val;
            break;
        }
        case E_LIST: {
            List *l = list_new(it);
            for (int i = 0; i < e->as.list.count; i++) list_push(it, l, eval_expr(it, e->as.list.items[i]));
            out = v_list(it, l);
            break;
        }
        case E_MAP: {
            Map *m = map_new(it);
            for (int i = 0; i < e->as.map.count; i++) {
                Value k = eval_expr(it, e->as.map.keys[i]);
                Value v = eval_expr(it, e->as.map.vals[i]);
                if (!key_is_valid(k)) rt_error(it, e->as.map.keys[i]->line, e->as.map.keys[i]->col, "字典的鍵只能是字串、數字、布林或無");
                map_set(it, m, k, v);
            }
            out = v_map(it, m);
            break;
        }
        case E_INDEX: {
            Value base = eval_expr(it, e->as.index.obj);
            Value ix = eval_expr(it, e->as.index.index);
            if (base.type == V_LIST) {
                int idx = value_to_index(it, ix, "清單索引");
                if (idx < 0 || idx >= base.as.list->len) rt_error(it, e->line, e->col, "清單索引 %d 超出範圍（長度 %d）", idx, base.as.list->len);
                out = base.as.list->items[idx];
            } else if (base.type == V_STR) {
                int idx = value_to_index(it, ix, "字串索引");
                const char *at = utf8_at(base.as.s->data, (size_t)(idx < 0 ? -1 : idx));
                if (!at || idx < 0) rt_error(it, e->line, e->col, "字串索引 %d 超出範圍", idx);
                uint32_t cp; int n = utf8_decode(at, &cp);
                out = v_str_len(it, at, (size_t)n);
            } else if (base.type == V_MAP) {
                int idx = map_find(base.as.map, ix);
                out = idx >= 0 ? base.as.map->vals[idx] : v_null();
            } else {
                rt_error(it, e->line, e->col, "這個值不能用 [] 索引");
            }
            break;
        }
        case E_UNARY: {
            Value v = eval_expr(it, e->as.unary.operand);
            if (e->as.unary.op == U_NEG) {
                if (v.type == V_INT) out = v_int(-v.as.i);
                else if (v.type == V_FLOAT) out = v_float(-v.as.f);
                else rt_error(it, e->line, e->col, "負號只能用於數字");
            } else out = v_bool(!value_truthy(v));
            break;
        }
        case E_BINARY: {
            BinOp op = e->as.binary.op;
            if (op == OP_AND) {
                Value l = eval_expr(it, e->as.binary.left);
                if (!value_truthy(l)) { out = v_bool(0); break; }
                Value r = eval_expr(it, e->as.binary.right);
                out = v_bool(value_truthy(r));
                break;
            }
            if (op == OP_OR) {
                Value l = eval_expr(it, e->as.binary.left);
                if (value_truthy(l)) { out = v_bool(1); break; }
                Value r = eval_expr(it, e->as.binary.right);
                out = v_bool(value_truthy(r));
                break;
            }
            Value l = eval_expr(it, e->as.binary.left);
            Value r = eval_expr(it, e->as.binary.right);
            switch (op) {
                case OP_ADD:
                    if (l.type == V_STR || r.type == V_STR) {
                        Value ls = l.type == V_STR ? l : value_to_str(it, l, 0);
                        Value rs = r.type == V_STR ? r : value_to_str(it, r, 0);
                        Buf b; buf_init(&b);
                        buf_putn(&b, ls.as.s->data, ls.as.s->len);
                        buf_putn(&b, rs.as.s->data, rs.as.s->len);
                        out = v_str_len(it, b.p ? b.p : "", b.len); buf_free(&b);
                    } else if (l.type == V_LIST && r.type == V_LIST) {
                        List *nl = list_new(it);
                        for (int i = 0; i < l.as.list->len; i++) list_push(it, nl, l.as.list->items[i]);
                        for (int i = 0; i < r.as.list->len; i++) list_push(it, nl, r.as.list->items[i]);
                        out = v_list(it, nl);
                    } else if (l.type == V_MAP && r.type == V_MAP) {
                        Map *nm = map_new(it);
                        for (int i = 0; i < l.as.map->len; i++) map_set(it, nm, l.as.map->keys[i], l.as.map->vals[i]);
                        for (int i = 0; i < r.as.map->len; i++) map_set(it, nm, r.as.map->keys[i], r.as.map->vals[i]);
                        out = v_map(it, nm);
                    } else if (l.type == V_INT && r.type == V_INT) out = v_int(l.as.i + r.as.i);
                    else if (value_is_number(l) && value_is_number(r)) out = v_float(value_num(l) + value_num(r));
                    else rt_error(it, e->line, e->col, "+ 不能用於這些型別");
                    break;
                case OP_SUB:
                    if (l.type == V_INT && r.type == V_INT) out = v_int(l.as.i - r.as.i);
                    else out = v_float(want_number(it, l, "左運算元") - want_number(it, r, "右運算元"));
                    break;
                case OP_MUL:
                    if (l.type == V_INT && r.type == V_INT) out = v_int(l.as.i * r.as.i);
                    else out = v_float(want_number(it, l, "左運算元") * want_number(it, r, "右運算元"));
                    break;
                case OP_DIV: {
                    double a = want_number(it, l, "左運算元"), b = want_number(it, r, "右運算元");
                    if (b == 0.0) rt_error(it, e->line, e->col, "除以零");
                    out = v_float(a / b);
                    break;
                }
                case OP_MOD:
                    if (l.type == V_INT && r.type == V_INT) {
                        if (r.as.i == 0) rt_error(it, e->line, e->col, "除以零");
                        out = v_int(l.as.i % r.as.i);
                    } else {
                        double a = want_number(it, l, "左運算元"), b = want_number(it, r, "右運算元");
                        if (b == 0.0) rt_error(it, e->line, e->col, "除以零");
                        out = v_float(fmod(a, b));
                    }
                    break;
                case OP_EQ: out = v_bool(value_equal(l, r)); break;
                case OP_NE: out = v_bool(!value_equal(l, r)); break;
                case OP_LT: case OP_LE: case OP_GT: case OP_GE: {
                    int c;
                    if (value_is_number(l) && value_is_number(r)) {
                        double a = value_num(l), b = value_num(r);
                        c = (a < b) ? -1 : (a > b ? 1 : 0);
                    } else if (l.type == V_STR && r.type == V_STR) {
                        int x = memcmp(l.as.s->data, r.as.s->data, l.as.s->len < r.as.s->len ? l.as.s->len : r.as.s->len);
                        if (x == 0) x = (l.as.s->len < r.as.s->len) ? -1 : (l.as.s->len > r.as.s->len ? 1 : 0);
                        c = x < 0 ? -1 : (x > 0 ? 1 : 0);
                    } else rt_error(it, e->line, e->col, "比較運算只能比較數字或字串");
                    if (op == OP_LT) out = v_bool(c < 0);
                    else if (op == OP_LE) out = v_bool(c <= 0);
                    else if (op == OP_GT) out = v_bool(c > 0);
                    else out = v_bool(c >= 0);
                    break;
                }
                default: break;
            }
            break;
        }
        case E_CALL: {
            Value callee = eval_expr(it, e->as.call.callee);
            int argc = e->as.call.argc;
            Value *argv = NULL;
            if (argc > 0) {
                argv = (Value *)xmalloc((size_t)argc * sizeof(Value));
                for (int i = 0; i < argc; i++) argv[i] = eval_expr(it, e->as.call.args[i]);
            }
            it->cur_line = e->line; it->cur_col = e->col;
            if (callee.type == V_BUILTIN) {
                if (call_builtin(it, callee.as.builtin, argc, argv, &out) != 0)
                    rt_error(it, e->line, e->col, "內建函式呼叫失敗");
            } else if (callee.type == V_FUNC) {
                Func *fn = callee.as.fn;
                if (argc != fn->nparams) rt_error(it, e->line, e->col, "函式「%s」需要 %d 個參數，卻給了 %d 個", fn->name, fn->nparams, argc);
                Env *ce = env_new(it, fn->env);
                for (int i = 0; i < argc; i++) env_define(it, ce, fn->params[i], argv[i], 0);
                int saved_sig = it->signal;
                Value saved_ret = it->ret_val;
                it->signal = 0; it->ret_val = v_null();
                exec_block(it, fn->body, ce);
                Value r = v_null();
                if (it->signal == 1) r = it->ret_val;
                else if (it->signal == 2 || it->signal == 3) {
                    it->signal = saved_sig; it->ret_val = saved_ret;
                    free(argv);
                    rt_error(it, e->line, e->col, "「抜けよ」或「続けよ」不在循環內");
                }
                it->signal = saved_sig; it->ret_val = saved_ret;
                out = r;
            } else {
                free(argv);
                rt_error(it, e->line, e->col, "這個值不是函式，不能呼叫");
            }
            free(argv);
            break;
        }
    }
    it->expr_depth--;
    return out;
}

static char *ui_eval_text_cb(void *ctx, void *opaque);
static int ui_run_handler_cb(void *ctx, void *opaque, const char *value);
static void ui_report_error_cb(void *ctx, const char *message);

static UiNode *ui_current(Interp *it) {
    if (it->ui_depth <= 0) return NULL;
    return it->ui_stack[it->ui_depth - 1];
}

static void exec_ui_stmt(Interp *it, Stmt *s, Env *env) {
    if (!it->ui_mode) rt_error(it, s->line, s->col, "UI 語句只能在「画面」模式下使用");
    switch (s->kind) {
        case S_PAGE: {
            if (it->ui) rt_error(it, s->line, s->col, "「画面」只能開啟一次");
            Value tv = eval_expr(it, s->as.page.title);
            Value ts = value_to_str(it, tv, 0);
            int w = 1000, h = 720;
            if (s->as.page.width) { Value v = eval_expr(it, s->as.page.width); w = (int)want_int(it, v, "寬度"); }
            if (s->as.page.height) { Value v = eval_expr(it, s->as.page.height); h = (int)want_int(it, v, "高度"); }
            if (w <= 0) w = 1000;
            if (h <= 0) h = 720;
            it->ui = ui_page_new(ts.as.s->data, w, h, it->source_path);
            if (!it->ui) rt_error(it, s->line, s->col, "無法建立頁面");
            it->ui_cb.ctx = it;
            it->ui_cb.eval_text = ui_eval_text_cb;
            it->ui_cb.run_handler = ui_run_handler_cb;
            it->ui_cb.report_error = ui_report_error_cb;
            ui_page_set_callbacks(it->ui, it->ui_cb);
            it->ui_stack[0] = it->ui->root;
            it->ui_depth = 1;
            break;
        }
        case S_WIDGET: {
            if (!it->ui) rt_error(it, s->line, s->col, "請先以「画面 ... を 開く」建立頁面");
            UiBind *eb = NULL, *hb = NULL;
            if (s->as.widget.value) {
                eb = (UiBind *)xcalloc(1, sizeof(UiBind));
                eb->expr = s->as.widget.value; eb->env = env; eb->event_kind = 0;
            }
            if (s->as.widget.handler) {
                hb = (UiBind *)xcalloc(1, sizeof(UiBind));
                hb->block = s->as.widget.handler; hb->env = env;
                hb->event_kind = s->as.widget.kind == UI_BUTTON ? 0 : (s->as.widget.kind == UI_INPUT ? 1 : 2);
            }
            UiNode *n = ui_node_new((UiKind)s->as.widget.kind, eb);
            if (!n) rt_error(it, s->line, s->col, "無法建立 UI 元件");
            if (hb) ui_node_set_handler(n, hb);
            ui_node_append(ui_current(it), n);
            break;
        }
        case S_LAYOUT_BEGIN: {
            if (!it->ui) rt_error(it, s->line, s->col, "請先以「画面 ... を 開く」建立頁面");
            if (it->ui_depth >= 64) rt_error(it, s->line, s->col, "UI 容器巢狀過深");
            UiBind *cb = NULL;
            if (s->as.layout.cond) {
                cb = (UiBind *)xcalloc(1, sizeof(UiBind));
                cb->expr = s->as.layout.cond;
                cb->env = env;
                cb->event_kind = 0;
            }
            UiNode *n = ui_node_new((UiKind)s->as.layout.kind, cb);
            if (!n) rt_error(it, s->line, s->col, "無法建立 UI 容器");
            ui_node_append(ui_current(it), n);
            it->ui_stack[it->ui_depth++] = n;
            break;
        }
        case S_LAYOUT_END: {
            if (!it->ui || it->ui_depth <= 1) rt_error(it, s->line, s->col, "沒有可關閉的 UI 容器");
            UiNode *cur = ui_current(it);
            if ((int)cur->kind != s->as.layout.kind) rt_error(it, s->line, s->col, "容器種類不匹配");
            it->ui_depth--;
            break;
        }
        default: break;
    }
}

static void exec_stmt(Interp *it, Stmt *s, Env *env) {
    it->cur_line = s->line; it->cur_col = s->col;
    switch (s->kind) {
        case S_LET: {
            Value v = eval_expr(it, s->as.let.value);
            env_define(it, env, s->as.let.name, v, s->is_const);
            break;
        }
        case S_ASSIGN: {
            Expr *t = s->as.assign.target;
            if (t->kind == E_VAR) {
                Value v = eval_expr(it, s->as.assign.value);
                int was_const = 0;
                if (!env_set(env, t->as.s, v, &was_const)) {
                    if (was_const) rt_error(it, s->line, s->col, "「%s」是常數，不能改寫", t->as.s);
                    rt_error(it, s->line, s->col, "變數「%s」不存在；請先用「値 %s は ...。」宣告", t->as.s, t->as.s);
                }
            } else if (t->kind == E_INDEX) {
                Value base = eval_expr(it, t->as.index.obj);
                Value ix = eval_expr(it, t->as.index.index);
                Value v = eval_expr(it, s->as.assign.value);
                if (base.type == V_LIST) {
                    int idx = value_to_index(it, ix, "清單索引");
                    if (idx < 0 || idx > base.as.list->len) rt_error(it, s->line, s->col, "清單索引 %d 超出範圍", idx);
                    if (idx == base.as.list->len) list_push(it, base.as.list, v);
                    else base.as.list->items[idx] = v;
                } else if (base.type == V_MAP) {
                    if (!key_is_valid(ix)) rt_error(it, s->line, s->col, "字典的鍵只能是字串、數字、布林或無");
                    map_set(it, base.as.map, ix, v);
                } else rt_error(it, s->line, s->col, "只有清單或字典可以用索引賦值");
            } else rt_error(it, s->line, s->col, "賦值目標不合法");
            break;
        }
        case S_EXPR: eval_expr(it, s->as.show.value); break;
        case S_SHOW: {
            Value v = eval_expr(it, s->as.show.value);
            Buf b; buf_init(&b);
            value_format(it, &b, v, 0);
            fwrite(b.p ? b.p : "", 1, b.len, stdout);
            fputc('\n', stdout);
            fflush(stdout);
            buf_free(&b);
            break;
        }
        case S_RETURN: {
            it->ret_val = s->as.ret.value ? eval_expr(it, s->as.ret.value) : v_null();
            it->signal = 1;
            break;
        }
        case S_BREAK: it->signal = 2; break;
        case S_CONTINUE: it->signal = 3; break;
        case S_IF: {
            Value c = eval_expr(it, s->as.ifs.cond);
            if (value_truthy(c)) {
                Env *ce = env_new(it, env);
                exec_block(it, s->as.ifs.then_b, ce);
            } else if (s->as.ifs.else_b) {
                Env *ce = env_new(it, env);
                exec_block(it, s->as.ifs.else_b, ce);
            }
            break;
        }
        case S_WHILE: {
            for (;;) {
                Value c = eval_expr(it, s->as.whiles.cond);
                if (!value_truthy(c)) break;
                maybe_gc(it);
                Env *ce = env_new(it, env);
                exec_block(it, s->as.whiles.body, ce);
                if (it->signal == 2) { it->signal = 0; break; }
                if (it->signal == 3) { it->signal = 0; continue; }
                if (it->signal == 1) break;
            }
            break;
        }
        case S_FOREACH: {
            Value iter = eval_expr(it, s->as.foreach.iter);
            if (iter.type != V_LIST && iter.type != V_MAP)
                rt_error(it, s->line, s->col, "「各」只能遍歷清單或字典");
            root_push(it, iter);
            int n = iter.type == V_LIST ? iter.as.list->len : iter.as.map->len;
            for (int i = 0; i < n; i++) {
                maybe_gc(it);
                Env *ce = env_new(it, env);
                Value item = iter.type == V_LIST ? iter.as.list->items[i] : iter.as.map->keys[i];
                env_define(it, ce, s->as.foreach.var, item, 0);
                exec_block(it, s->as.foreach.body, ce);
                if (it->signal == 2) { it->signal = 0; break; }
                if (it->signal == 3) { it->signal = 0; continue; }
                if (it->signal == 1) break;
            }
            root_pop(it);
            break;
        }
        case S_FUNC: {
            Func *fn = (Func *)obj_new(it, sizeof(Func), O_FUNC);
            fn->name = s->as.func.name;
            fn->params = (const char **)s->as.func.params;
            fn->nparams = s->as.func.nparams;
            fn->body = s->as.func.body;
            fn->env = env;
            env_define(it, env, s->as.func.name, v_func(fn), 0);
            break;
        }
        case S_PAGE: case S_WIDGET: case S_LAYOUT_BEGIN: case S_LAYOUT_END:
            exec_ui_stmt(it, s, env);
            break;
    }
}

static void exec_block(Interp *it, Block *b, Env *env) {
    Env *saved_env = it->cur_env;
    it->cur_env = env;
    frame_push(it, env);
    for (int i = 0; i < b->count && it->signal == 0; i++) {
        maybe_gc(it);
        exec_stmt(it, b->stmts[i], env);
    }
    frame_pop(it);
    it->cur_env = saved_env;
}

/* ==========================================================================
 * 6. 頂層執行守衛與 UI callback
 * ======================================================================== */

static int run_block_guarded(Interp *it, Block *b, Env *env, int is_top) {
    ErrorFrame f;
    f.prev = it->err_frame;
    f.frame_count = it->frame_count;
    f.root_count = it->root_count;
    f.eval_depth = it->eval_depth;
    f.signal = it->signal;
    f.cur_env = it->cur_env;
    it->err_frame = &f;
    if (setjmp(f.buf)) {
        it->err_frame = f.prev;
        it->frame_count = f.frame_count;
        it->root_count = f.root_count;
        it->eval_depth = f.eval_depth;
        it->signal = f.signal;
        it->cur_env = f.cur_env;
        return -1;
    }
    exec_block(it, b, env);
    it->err_frame = f.prev;
    if (is_top) {
        if (it->signal == 1) {
            it->signal = 0;
            it->cur_line = 1; it->cur_col = 1;
            rt_error(it, 1, 1, "「返せ」不能用在函式外");
        }
        if (it->signal == 2 || it->signal == 3) {
            it->signal = 0;
            rt_error(it, 1, 1, "「抜けよ」或「続けよ」不在循環內");
        }
    }
    return 0;
}

static char *ui_eval_text_cb(void *ctx, void *opaque) {
    Interp *it = (Interp *)ctx;
    UiBind *b = (UiBind *)opaque;
    if (!b || !b->expr) return xstrdup("");
    ErrorFrame f;
    f.prev = it->err_frame; f.frame_count = it->frame_count; f.root_count = it->root_count;
    f.eval_depth = it->eval_depth; f.signal = it->signal; f.cur_env = it->cur_env;
    it->err_frame = &f;
    if (setjmp(f.buf)) {
        it->err_frame = f.prev; it->frame_count = f.frame_count; it->root_count = f.root_count;
        it->eval_depth = f.eval_depth; it->signal = f.signal; it->cur_env = f.cur_env;
        if (it->ui && it->ui_cb.report_error) it->ui_cb.report_error(it, it->err_msg);
        return xstrdup("");
    }
    Env *saved_env = it->cur_env;
    it->cur_env = b->env;
    Value v = eval_expr(it, b->expr);
    it->cur_env = saved_env;
    it->err_frame = f.prev;
    Value sv = value_to_str(it, v, 0);
    char *r = xstrdup(sv.as.s->data);
    return r;
}

static int ui_run_handler_cb(void *ctx, void *opaque, const char *value) {
    Interp *it = (Interp *)ctx;
    UiBind *b = (UiBind *)opaque;
    if (!b || !b->block) return 0;
    if (b->event_kind == 1 && value) {
        env_set(it->global, "入力値", v_str(it, value), NULL);
    } else if (b->event_kind == 2 && value) {
        env_set(it->global, "切替値", v_str(it, value), NULL);
    }
    ErrorFrame f;
    f.prev = it->err_frame; f.frame_count = it->frame_count; f.root_count = it->root_count;
    f.eval_depth = it->eval_depth; f.signal = it->signal; f.cur_env = it->cur_env;
    it->err_frame = &f;
    if (setjmp(f.buf)) {
        it->err_frame = f.prev; it->frame_count = f.frame_count; it->root_count = f.root_count;
        it->eval_depth = f.eval_depth; it->signal = f.signal; it->cur_env = f.cur_env;
        if (it->ui_cb.report_error) it->ui_cb.report_error(it, it->err_msg);
        return 1;
    }
    Env *ce = env_new(it, b->env);
    it->signal = 0;
    exec_block(it, b->block, ce);
    it->err_frame = f.prev;
    it->signal = 0;
    it->eval_depth = 0;
    return 0;
}

static void ui_report_error_cb(void *ctx, const char *message) {
    Interp *it = (Interp *)ctx;
    if (message) fprintf(stderr, "和華: %s\n", message);
    if (it && it->ui && message) ui_page_show_error(it->ui, message);
    fflush(stderr);
}

/* ==========================================================================
 * 7. 檔案／系統／網路原語與內建函式
 * ======================================================================== */

#ifdef _WIN32
static char *read_file_utf8(const char *path, size_t *out_len) {
    wchar_t *wp = u8_to_w(path);
    if (!wp) return NULL;
    FILE *f = _wfopen(wp, L"rb");
    free(wp);
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz < 0) { fclose(f); return NULL; }
    fseek(f, 0, SEEK_SET);
    char *buf = (char *)xmalloc((size_t)sz + 1);
    size_t n = fread(buf, 1, (size_t)sz, f);
    buf[n] = 0;
    fclose(f);
    if (out_len) *out_len = n;
    return buf;
}
static int write_file_utf8(const char *path, const char *data, size_t len, int append) {
    wchar_t *wp = u8_to_w(path);
    if (!wp) return 0;
    FILE *f = _wfopen(wp, append ? L"ab" : L"wb");
    free(wp);
    if (!f) return 0;
    size_t n = fwrite(data, 1, len, f);
    int ok = (n == len);
    if (fclose(f) != 0) ok = 0;
    return ok;
}
static int file_exists_utf8(const char *path) {
    wchar_t *wp = u8_to_w(path);
    if (!wp) return 0;
    DWORD a = GetFileAttributesW(wp);
    free(wp);
    return a != INVALID_FILE_ATTRIBUTES;
}
static int make_dir_utf8(const char *path) {
    wchar_t *wp = u8_to_w(path);
    if (!wp) return 0;
    BOOL ok = CreateDirectoryW(wp, NULL);
    DWORD e = GetLastError();
    free(wp);
    if (ok) return 1;
    return e == ERROR_ALREADY_EXISTS;
}
static int delete_path_utf8(const char *path) {
    wchar_t *wp = u8_to_w(path);
    if (!wp) return 0;
    DWORD a = GetFileAttributesW(wp);
    int ok = 0;
    if (a != INVALID_FILE_ATTRIBUTES) {
        if (a & FILE_ATTRIBUTE_DIRECTORY) ok = RemoveDirectoryW(wp) ? 1 : 0;
        else ok = DeleteFileW(wp) ? 1 : 0;
    }
    free(wp);
    return ok;
}
static int cmp_names(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}
static List *list_dir_names(Interp *it, const char *path) {
    wchar_t *wp = u8_to_w(path && *path ? path : ".");
    if (!wp) return NULL;
    size_t wl = wcslen(wp);
    wchar_t *pat = (wchar_t *)xmalloc((wl + 4) * sizeof(wchar_t));
    wcscpy(pat, wp);
    if (wl == 0 || pat[wl-1] != L'\\') { pat[wl++] = L'\\'; pat[wl] = 0; }
    wcscat(pat, L"*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    free(pat); free(wp);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    List *l = list_new(it);
    char **names = NULL; int n = 0, cap = 0;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        char *u = w_to_u8(fd.cFileName);
        if (!u) continue;
        if (n == cap) { cap = cap ? cap * 2 : 16; names = (char **)xrealloc(names, (size_t)cap * sizeof(char *)); }
        names[n++] = u;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    qsort(names, (size_t)n, sizeof(char *), cmp_names);
    for (int i = 0; i < n; i++) { list_push(it, l, v_str(it, names[i])); free(names[i]); }
    free(names);
    return l;
}
static char *current_dir_utf8(void) {
    wchar_t buf[4096];
    if (!GetCurrentDirectoryW(4096, buf)) return xstrdup("");
    char *r = w_to_u8(buf);
    return r ? r : xstrdup("");
}
static char *env_get_utf8(const char *name) {
    wchar_t *wn = u8_to_w(name);
    if (!wn) return NULL;
    DWORD n = GetEnvironmentVariableW(wn, NULL, 0);
    if (n == 0) { free(wn); return NULL; }
    wchar_t *wv = (wchar_t *)xmalloc((size_t)n * sizeof(wchar_t));
    DWORD got = GetEnvironmentVariableW(wn, wv, n);
    free(wn);
    if (got == 0) { free(wv); return NULL; }
    char *r = w_to_u8(wv);
    free(wv);
    return r;
}
static Map *env_all_map(Interp *it) {
    Map *m = map_new(it);
    LPWCH block = GetEnvironmentStringsW();
    if (!block) return m;
    const wchar_t *p = block;
    while (*p) {
        size_t len = wcslen(p);
        if (p[0] != L'=' && len > 0) {
            const wchar_t *eq = wcschr(p, L'=');
            if (eq) {
                wchar_t *k = (wchar_t *)xmalloc((size_t)(eq - p + 1) * sizeof(wchar_t));
                wmemcpy(k, p, (size_t)(eq - p)); k[eq - p] = 0;
                char *ku = w_to_u8(k), *vu = w_to_u8(eq + 1);
                free(k);
                if (ku && vu) map_set(it, m, v_str(it, ku), v_str(it, vu));
                free(ku); free(vu);
            }
        }
        p += len + 1;
    }
    FreeEnvironmentStringsW(block);
    return m;
}
static int utf8_valid(const char *s, size_t len) {
    size_t i = 0;
    while (i < len) {
        unsigned char c = (unsigned char)s[i];
        int n;
        if (c < 0x80) n = 1;
        else if ((c & 0xE0) == 0xC0) n = 2;
        else if ((c & 0xF0) == 0xE0) n = 3;
        else if ((c & 0xF8) == 0xF0) n = 4;
        else return 0;
        if (i + (size_t)n > len) return 0;
        for (int k = 1; k < n; k++) if (((unsigned char)s[i+k] & 0xC0) != 0x80) return 0;
        i += (size_t)n;
    }
    return 1;
}
static char *acp_to_utf8(const char *s, size_t len) {
    int n = MultiByteToWideChar(CP_ACP, 0, s, (int)len, NULL, 0);
    if (n <= 0) return xstrndup(s, len);
    wchar_t *w = (wchar_t *)xmalloc((size_t)n * sizeof(wchar_t));
    MultiByteToWideChar(CP_ACP, 0, s, (int)len, w, n);
    int u = WideCharToMultiByte(CP_UTF8, 0, w, n, NULL, 0, NULL, NULL);
    char *r = (char *)xmalloc((size_t)u + 1);
    WideCharToMultiByte(CP_UTF8, 0, w, n, r, u, NULL, NULL);
    r[u] = 0;
    free(w);
    return r;
}
static char *run_command_utf8(const char *cmd) {
    wchar_t *wcmd = u8_to_w(cmd);
    if (!wcmd) return xstrdup("");
    const wchar_t *prefix = L"chcp 65001>nul & ";
    size_t pl = wcslen(prefix), cl = wcslen(wcmd);
    wchar_t *full = (wchar_t *)xmalloc((pl + cl + 1) * sizeof(wchar_t));
    wmemcpy(full, prefix, pl); wmemcpy(full + pl, wcmd, cl + 1);
    free(wcmd);
    FILE *f = _wpopen(full, L"rb");
    free(full);
    if (!f) return xstrdup("");
    Buf b; buf_init(&b);
    char tmp[4096]; size_t n;
    while ((n = fread(tmp, 1, sizeof tmp, f)) > 0) buf_putn(&b, tmp, n);
    _pclose(f);
    char *raw = buf_take(&b);
    size_t rn = strlen(raw);
    if (utf8_valid(raw, rn)) return raw;
    char *conv = acp_to_utf8(raw, rn);
    free(raw);
    return conv;
}
#else
#include <dirent.h>
#include <sys/wait.h>
static char *read_file_utf8(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    char *buf = (char *)xmalloc((size_t)sz + 1); size_t n = fread(buf, 1, (size_t)sz, f); buf[n] = 0; fclose(f);
    if (out_len) *out_len = n; return buf;
}
static int write_file_utf8(const char *path, const char *data, size_t len, int append) {
    FILE *f = fopen(path, append ? "ab" : "wb"); if (!f) return 0;
    size_t n = fwrite(data, 1, len, f); int ok = (n == len); if (fclose(f) != 0) ok = 0; return ok;
}
static int file_exists_utf8(const char *path) { struct stat st; return stat(path, &st) == 0; }
static int make_dir_utf8(const char *path) { return mkdir(path, 0777) == 0 || errno == EEXIST; }
static int delete_path_utf8(const char *path) { return remove(path) == 0; }
static int cmp_names(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }
static List *list_dir_names(Interp *it, const char *path) {
    DIR *d = opendir(path && *path ? path : "."); if (!d) return NULL;
    List *l = list_new(it); struct dirent *de;
    char **names = NULL; int n = 0, cap = 0;
    while ((de = readdir(d))) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        if (n == cap) { cap = cap ? cap * 2 : 16; names = (char **)xrealloc(names, (size_t)cap * sizeof(char *)); }
        names[n++] = xstrdup(de->d_name);
    }
    closedir(d);
    qsort(names, (size_t)n, sizeof(char *), cmp_names);
    for (int i = 0; i < n; i++) { list_push(it, l, v_str(it, names[i])); free(names[i]); }
    free(names); return l;
}
static char *current_dir_utf8(void) { char b[4096]; if (!getcwd(b, sizeof b)) return xstrdup(""); return xstrdup(b); }
static char *env_get_utf8(const char *name) { const char *v = getenv(name); return v ? xstrdup(v) : NULL; }
static Map *env_all_map(Interp *it) {
    extern char **environ; Map *m = map_new(it);
    for (char **e = environ; e && *e; e++) {
        char *eq = strchr(*e, '='); if (!eq) continue;
        map_set(it, m, v_str_len(it, *e, (size_t)(eq - *e)), v_str(it, eq + 1));
    }
    return m;
}
static char *run_command_utf8(const char *cmd) {
    FILE *f = popen(cmd, "r"); if (!f) return xstrdup("");
    Buf b; buf_init(&b); char tmp[4096]; size_t n;
    while ((n = fread(tmp, 1, sizeof tmp, f)) > 0) buf_putn(&b, tmp, n);
    pclose(f); return buf_take(&b);
}
#endif

#if defined(_WIN32)
static long long now_ms(void) {
    FILETIME ft; GetSystemTimeAsFileTime(&ft);
    unsigned long long t = ((unsigned long long)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    return (long long)((t - 116444736000000000ULL) / 10000ULL);
}
static void sleep_ms(int ms) { Sleep((DWORD)ms); }
#else
static long long now_ms(void) { struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000; }
static void sleep_ms(int ms) { usleep((useconds_t)ms * 1000); }
#endif

/* ---- 參數檢查小工具 ---- */
static void bi_args(Interp *it, int argc, int min, int max, const char *name) {
    if (argc < min || (max >= 0 && argc > max)) {
        if (min == max) rt_error(it, 0, 0, "%s 需要 %d 個參數，卻給了 %d 個", name, min, argc);
        rt_error(it, 0, 0, "%s 的參數數量不正確（給了 %d 個）", name, argc);
    }
}

static int bi_print(Interp *it, int argc, Value *argv, Value *out) {
    for (int i = 0; i < argc; i++) {
        if (i) fputc(' ', stdout);
        Buf b; buf_init(&b); value_format(it, &b, argv[i], 0);
        fwrite(b.p ? b.p : "", 1, b.len, stdout); buf_free(&b);
    }
    fputc('\n', stdout); fflush(stdout); *out = v_null(); return 0;
}
static int bi_write(Interp *it, int argc, Value *argv, Value *out) {
    for (int i = 0; i < argc; i++) {
        if (i) fputc(' ', stdout);
        Buf b; buf_init(&b); value_format(it, &b, argv[i], 0);
        fwrite(b.p ? b.p : "", 1, b.len, stdout); buf_free(&b);
    }
    fflush(stdout); *out = v_null(); return 0;
}
static int bi_tostr(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "文字列");
    *out = value_to_str(it, argv[0], 0); return 0;
}
static int parse_number_value(Interp *it, Value v, Value *out) {
    if (v.type == V_INT || v.type == V_FLOAT) { *out = v; return 1; }
    if (v.type == V_BOOL) { *out = v_int(v.as.b); return 1; }
    if (v.type != V_STR) return 0;
    const char *s = v.as.s->data;
    while (*s && isspace((unsigned char)*s)) s++;
    if (!*s) return 0;
    char *end = NULL; errno = 0;
    double d = strtod(s, &end);
    if (end == s) return 0;
    while (*end && isspace((unsigned char)*end)) end++;
    if (*end) return 0;
    int has_float = 0;
    for (const char *p = s; p < end; p++) if (*p == '.' || *p == 'e' || *p == 'E') has_float = 1;
    if (!has_float) {
        errno = 0; char *iend = NULL; long long iv = strtoll(s, &iend, 10);
        if (iend != s && errno == 0) { while (*iend && isspace((unsigned char)*iend)) iend++; if (!*iend) { *out = v_int(iv); return 1; } }
    }
    *out = v_float(d);
    return 1;
}
static int bi_tonum(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "数値");
    if (!parse_number_value(it, argv[0], out)) *out = v_null();
    return 0;
}
static int bi_toint(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "整数");
    Value v;
    if (!parse_number_value(it, argv[0], &v)) { *out = v_null(); return 0; }
    if (v.type == V_INT) *out = v;
    else *out = v_int((long long)v.as.f);
    return 0;
}
static int bi_tofloat(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "小数");
    Value v;
    if (!parse_number_value(it, argv[0], &v)) { *out = v_null(); return 0; }
    *out = v_float(value_num(v)); return 0;
}
static int bi_tobool(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "真偽");
    *out = v_bool(value_truthy(argv[0])); return 0;
}
static int bi_type(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "種類");
    const char *n = "無";
    switch (argv[0].type) {
        case V_NULL: n = "無"; break;
        case V_BOOL: n = "真偽"; break;
        case V_INT: n = "整数"; break;
        case V_FLOAT: n = "小数"; break;
        case V_STR: n = "文字列"; break;
        case V_LIST: n = "一覧"; break;
        case V_MAP: n = "辞"; break;
        case V_FUNC: case V_BUILTIN: n = "関数"; break;
    }
    *out = v_str(it, n); return 0;
}
static int bi_len(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "長さ");
    switch (argv[0].type) {
        case V_STR: *out = v_int((long long)utf8_cp_count(argv[0].as.s->data)); break;
        case V_LIST: *out = v_int(argv[0].as.list->len); break;
        case V_MAP: *out = v_int(argv[0].as.map->len); break;
        default: rt_error(it, 0, 0, "長さ 不能用於這個型別");
    }
    return 0;
}
static int bi_bytelen(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "バイト長");
    *out = v_int((long long)argv[0].as.s->len); return 0;
}
static int bi_push(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 2, -1, "押す");
    if (argv[0].type != V_LIST) rt_error(it, 0, 0, "押す 的第一個參數必須是清單");
    for (int i = 1; i < argc; i++) list_push(it, argv[0].as.list, argv[i]);
    *out = argv[0]; return 0;
}
static int bi_pop(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "取る");
    if (argv[0].type != V_LIST) rt_error(it, 0, 0, "取る 的參數必須是清單");
    List *l = argv[0].as.list;
    *out = l->len ? l->items[--l->len] : v_null();
    return 0;
}
static int bi_insert(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 3, 3, "挿す");
    if (argv[0].type != V_LIST) rt_error(it, 0, 0, "挿す 的第一個參數必須是清單");
    List *l = argv[0].as.list; int idx = value_to_index(it, argv[1], "插入位置");
    if (idx < 0 || idx > l->len) rt_error(it, 0, 0, "插入位置 %d 超出範圍", idx);
    list_reserve(it, l, l->len + 1);
    for (int i = l->len; i > idx; i--) l->items[i] = l->items[i-1];
    l->items[idx] = argv[2]; l->len++;
    *out = argv[0]; return 0;
}
static int bi_delete(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 2, "消す");
    if (argc == 1) {
        if (argv[0].type != V_STR) rt_error(it, 0, 0, "消す〈path〉 需要字串路徑");
        *out = v_bool(delete_path_utf8(argv[0].as.s->data)); return 0;
    }
    if (argv[0].type == V_LIST) {
        List *l = argv[0].as.list; int idx = value_to_index(it, argv[1], "清單索引");
        if (idx < 0 || idx >= l->len) { *out = v_bool(0); return 0; }
        for (int i = idx; i + 1 < l->len; i++) l->items[i] = l->items[i+1];
        l->len--; *out = v_bool(1); return 0;
    }
    if (argv[0].type == V_MAP) {
        *out = v_bool(map_delete(argv[0].as.map, argv[1])); return 0;
    }
    rt_error(it, 0, 0, "消す 需要檔案路徑、清單或字典");
    return 0;
}
static int value_rank(Value v) {
    switch (v.type) { case V_NULL: return 0; case V_BOOL: return 1; case V_INT: case V_FLOAT: return 2; case V_STR: return 3; case V_LIST: return 4; case V_MAP: return 5; default: return 6; }
}
static int value_sort_cmp(const void *pa, const void *pb) {
    Value a = *(const Value *)pa, b = *(const Value *)pb;
    if (value_is_number(a) && value_is_number(b)) {
        double x = value_num(a), y = value_num(b);
        return x < y ? -1 : (x > y ? 1 : 0);
    }
    if (a.type == V_STR && b.type == V_STR) return strcmp(a.as.s->data, b.as.s->data);
    int ra = value_rank(a), rb = value_rank(b);
    return ra < rb ? -1 : (ra > rb ? 1 : 0);
}
static int bi_sort(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "並べ替え");
    if (argv[0].type != V_LIST) rt_error(it, 0, 0, "並べ替え 的參數必須是清單");
    List *l = argv[0].as.list;
    if (l->len > 1) qsort(l->items, (size_t)l->len, sizeof(Value), value_sort_cmp);
    *out = argv[0]; return 0;
}
static int bi_reverse(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "逆順");
    if (argv[0].type != V_LIST) rt_error(it, 0, 0, "逆順 的參數必須是清單");
    List *l = argv[0].as.list;
    for (int i = 0; i < l->len / 2; i++) { Value t = l->items[i]; l->items[i] = l->items[l->len-1-i]; l->items[l->len-1-i] = t; }
    *out = argv[0]; return 0;
}
static int bi_keys(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "鍵");
    if (argv[0].type != V_MAP) rt_error(it, 0, 0, "鍵 的參數必須是字典");
    List *l = list_new(it); Map *m = argv[0].as.map;
    for (int i = 0; i < m->len; i++) list_push(it, l, m->keys[i]);
    *out = v_list(it, l); return 0;
}
static int bi_values(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "値一覧");
    if (argv[0].type != V_MAP) rt_error(it, 0, 0, "値一覧 的參數必須是字典");
    List *l = list_new(it); Map *m = argv[0].as.map;
    for (int i = 0; i < m->len; i++) list_push(it, l, m->vals[i]);
    *out = v_list(it, l); return 0;
}
static int bi_has(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 2, 2, "有る");
    if (argv[0].type != V_MAP) rt_error(it, 0, 0, "有る 的第一個參數必須是字典");
    *out = v_bool(map_find(argv[0].as.map, argv[1]) >= 0); return 0;
}
static int bi_slice(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 2, 3, "切り出し");
    if (argv[0].type != V_STR) rt_error(it, 0, 0, "切り出し 的第一個參數必須是字串");
    long start = (long)want_int(it, argv[1], "起始位置");
    long len = argc >= 3 ? (long)want_int(it, argv[2], "長度") : -1;
    char *r = utf8_substr(argv[0].as.s->data, start, len);
    *out = v_str_take(it, r); return 0;
}
static int bi_split(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 2, 2, "分割");
    if (argv[0].type != V_STR || argv[1].type != V_STR) rt_error(it, 0, 0, "分割 的參數必須是字串");
    const char *s = argv[0].as.s->data, *sep = argv[1].as.s->data;
    size_t sl = strlen(sep);
    List *l = list_new(it);
    if (!*s) { *out = v_list(it, l); return 0; }
    if (sl == 0) {
        const char *p = s;
        while (*p) { uint32_t cp; int n = utf8_decode(p, &cp); list_push(it, l, v_str_len(it, p, (size_t)n)); p += n; }
        *out = v_list(it, l); return 0;
    }
    const char *p = s;
    for (;;) {
        const char *q = strstr(p, sep);
        if (!q) { list_push(it, l, v_str(it, p)); break; }
        list_push(it, l, v_str_len(it, p, (size_t)(q - p)));
        p = q + sl;
    }
    *out = v_list(it, l); return 0;
}
static int bi_join(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 2, "結合");
    if (argv[0].type != V_LIST) rt_error(it, 0, 0, "結合 的第一個參數必須是清單");
    const char *sep = argc >= 2 ? want_str(it, argv[1], "分隔字串") : "";
    Buf b; buf_init(&b); List *l = argv[0].as.list;
    for (int i = 0; i < l->len; i++) {
        if (i) buf_puts(&b, sep);
        Buf t; buf_init(&t); value_format(it, &t, l->items[i], 0); buf_putn(&b, t.p ? t.p : "", t.len); buf_free(&t);
    }
    *out = v_str_len(it, b.p ? b.p : "", b.len); buf_free(&b); return 0;
}
static int bi_replace(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 3, 3, "置換");
    if (argv[0].type != V_STR || argv[1].type != V_STR || argv[2].type != V_STR) rt_error(it, 0, 0, "置換 的參數必須是字串");
    const char *s = argv[0].as.s->data, *from = argv[1].as.s->data, *to = argv[2].as.s->data;
    size_t fl = strlen(from);
    if (fl == 0) { *out = argv[0]; return 0; }
    Buf b; buf_init(&b); const char *p = s;
    for (;;) {
        const char *q = strstr(p, from);
        if (!q) { buf_puts(&b, p); break; }
        buf_putn(&b, p, (size_t)(q - p)); buf_puts(&b, to); p = q + fl;
    }
    *out = v_str_len(it, b.p ? b.p : "", b.len); buf_free(&b); return 0;
}
static int bi_find(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 2, 2, "探す");
    if (argv[0].type != V_STR || argv[1].type != V_STR) rt_error(it, 0, 0, "探す 的參數必須是字串");
    const char *s = argv[0].as.s->data, *sub = argv[1].as.s->data;
    const char *q = strstr(s, sub);
    if (!q) { *out = v_int(-1); return 0; }
    char *pre = xstrndup(s, (size_t)(q - s));
    long long idx = (long long)utf8_cp_count(pre);
    free(pre);
    *out = v_int(idx); return 0;
}
static int bi_contains(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 2, 2, "含む");
    if (argv[0].type == V_STR) {
        if (argv[1].type != V_STR) rt_error(it, 0, 0, "含む 對字串需要字串子字串");
        *out = v_bool(strstr(argv[0].as.s->data, argv[1].as.s->data) != NULL);
    } else if (argv[0].type == V_LIST) {
        int found = 0;
        for (int i = 0; i < argv[0].as.list->len; i++) if (value_equal(argv[0].as.list->items[i], argv[1])) { found = 1; break; }
        *out = v_bool(found);
    } else if (argv[0].type == V_MAP) {
        *out = v_bool(map_find(argv[0].as.map, argv[1]) >= 0);
    } else rt_error(it, 0, 0, "含む 需要字串、清單或字典");
    return 0;
}
static int bi_startswith(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 2, 2, "始まる");
    if (argv[0].type != V_STR || argv[1].type != V_STR) rt_error(it, 0, 0, "始まる 的參數必須是字串");
    size_t n = argv[1].as.s->len;
    *out = v_bool(argv[0].as.s->len >= n && memcmp(argv[0].as.s->data, argv[1].as.s->data, n) == 0); return 0;
}
static int bi_endswith(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 2, 2, "終わる");
    if (argv[0].type != V_STR || argv[1].type != V_STR) rt_error(it, 0, 0, "終わる 的參數必須是字串");
    size_t n = argv[1].as.s->len;
    *out = v_bool(argv[0].as.s->len >= n && memcmp(argv[0].as.s->data + argv[0].as.s->len - n, argv[1].as.s->data, n) == 0); return 0;
}
static int bi_trim(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "整える");
    if (argv[0].type != V_STR) rt_error(it, 0, 0, "整える 的參數必須是字串");
    const char *p = argv[0].as.s->data;
    for (;;) {
        uint32_t cp; int n = utf8_decode(p, &cp);
        if (!*p || !(cp <= 32 || cp == 0x3000)) break;
        p += n;
    }
    Buf b; buf_init(&b); size_t valid = 0;
    while (*p) {
        uint32_t cp; int n = utf8_decode(p, &cp);
        buf_putn(&b, p, (size_t)n);
        if (!(cp <= 32 || cp == 0x3000)) valid = b.len;
        p += n;
    }
    b.len = valid; if (b.p) b.p[valid] = 0;
    *out = v_str_len(it, b.p ? b.p : "", b.len); buf_free(&b); return 0;
}
static int bi_upper(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "大文字");
    if (argv[0].type != V_STR) rt_error(it, 0, 0, "大文字 的參數必須是字串");
    Buf b; buf_init(&b);
    for (size_t i = 0; i < argv[0].as.s->len; i++) buf_putc(&b, (char)toupper((unsigned char)argv[0].as.s->data[i]));
    *out = v_str_len(it, b.p ? b.p : "", b.len); buf_free(&b); return 0;
}
static int bi_lower(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "小文字");
    if (argv[0].type != V_STR) rt_error(it, 0, 0, "小文字 的參數必須是字串");
    Buf b; buf_init(&b);
    for (size_t i = 0; i < argv[0].as.s->len; i++) buf_putc(&b, (char)tolower((unsigned char)argv[0].as.s->data[i]));
    *out = v_str_len(it, b.p ? b.p : "", b.len); buf_free(&b); return 0;
}
static int bi_abs(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "絶対値");
    if (argv[0].type == V_INT) *out = v_int(argv[0].as.i < 0 ? -argv[0].as.i : argv[0].as.i);
    else if (argv[0].type == V_FLOAT) *out = v_float(fabs(argv[0].as.f));
    else rt_error(it, 0, 0, "絶対値 需要數字");
    return 0;
}
static int bi_sqrt(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "平方根");
    *out = v_float(sqrt(want_number(it, argv[0], "平方根"))); return 0;
}
static int bi_ceil(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "切り上げ");
    *out = v_int((long long)ceil(want_number(it, argv[0], "切り上げ"))); return 0;
}
static int bi_floor(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "切り捨て");
    *out = v_int((long long)floor(want_number(it, argv[0], "切り捨て"))); return 0;
}
static int bi_round(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "丸め");
    *out = v_int((long long)round(want_number(it, argv[0], "丸め"))); return 0;
}
static int bi_max(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, -1, "最大");
    Value m = argv[0];
    for (int i = 1; i < argc; i++) {
        if (value_is_number(argv[i]) && value_is_number(m)) { if (value_num(argv[i]) > value_num(m)) m = argv[i]; }
        else if (argv[i].type == V_STR && m.type == V_STR) { if (strcmp(argv[i].as.s->data, m.as.s->data) > 0) m = argv[i]; }
        else rt_error(it, 0, 0, "最大 只能比較數字或字串");
    }
    *out = m; return 0;
}
static int bi_min(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, -1, "最小");
    Value m = argv[0];
    for (int i = 1; i < argc; i++) {
        if (value_is_number(argv[i]) && value_is_number(m)) { if (value_num(argv[i]) < value_num(m)) m = argv[i]; }
        else if (argv[i].type == V_STR && m.type == V_STR) { if (strcmp(argv[i].as.s->data, m.as.s->data) < 0) m = argv[i]; }
        else rt_error(it, 0, 0, "最小 只能比較數字或字串");
    }
    *out = m; return 0;
}
static int bi_rand(Interp *it, int argc, Value *argv, Value *out) {
    (void)argv; bi_args(it, argc, 0, 0, "乱数");
    *out = v_float((double)rand() / ((double)RAND_MAX + 1.0)); return 0;
}
static int bi_randint(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 2, 2, "乱数整数");
    long long a = want_int(it, argv[0], "下界"), b = want_int(it, argv[1], "上界");
    if (a > b) { long long t = a; a = b; b = t; }
    if (b == a) *out = v_int(a);
    else *out = v_int(a + (long long)((double)rand() / ((double)RAND_MAX + 1.0) * (double)(b - a + 1)));
    return 0;
}
static int bi_read(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "読む");
    size_t n = 0; char *s = read_file_utf8(want_str(it, argv[0], "路徑"), &n);
    if (!s) { *out = v_null(); return 0; }
    *out = v_str_len(it, s, n); free(s); return 0;
}
static int bi_writefile(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 2, 2, "書く");
    const char *path = want_str(it, argv[0], "路徑");
    const char *data = want_str(it, argv[1], "內容");
    *out = v_bool(write_file_utf8(path, data, strlen(data), 0)); return 0;
}
static int bi_append(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 2, 2, "追記");
    const char *path = want_str(it, argv[0], "路徑");
    const char *data = want_str(it, argv[1], "內容");
    *out = v_bool(write_file_utf8(path, data, strlen(data), 1)); return 0;
}
static int bi_exists(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "存在");
    *out = v_bool(file_exists_utf8(want_str(it, argv[0], "路徑"))); return 0;
}
static int bi_listdir(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "一覧");
    List *l = list_dir_names(it, want_str(it, argv[0], "路徑"));
    *out = l ? v_list(it, l) : v_null(); return 0;
}
static int bi_mkdir(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "作る");
    *out = v_bool(make_dir_utf8(want_str(it, argv[0], "路徑"))); return 0;
}
static int bi_cwd(Interp *it, int argc, Value *argv, Value *out) {
    (void)argv; bi_args(it, argc, 0, 0, "現在地");
    char *s = current_dir_utf8(); *out = v_str_take(it, s); return 0;
}
static int bi_env(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "環境");
    char *s = env_get_utf8(want_str(it, argv[0], "變數名"));
    *out = s ? v_str_take(it, s) : v_null(); return 0;
}
static int bi_envall(Interp *it, int argc, Value *argv, Value *out) {
    (void)argv; bi_args(it, argc, 0, 0, "環境一覧");
    *out = v_map(it, env_all_map(it)); return 0;
}
static int bi_exec(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "実行");
    char *s = run_command_utf8(want_str(it, argv[0], "命令"));
    *out = v_str_take(it, s); return 0;
}
static int bi_argv(Interp *it, int argc, Value *argv, Value *out) {
    (void)argv; bi_args(it, argc, 0, 0, "引数");
    List *l = list_new(it);
    for (int i = 0; i < it->script_argc; i++) list_push(it, l, v_str(it, it->script_args[i]));
    *out = v_list(it, l); return 0;
}
static int bi_now(Interp *it, int argc, Value *argv, Value *out) {
    (void)argv; bi_args(it, argc, 0, 0, "時");
    *out = v_int(now_ms()); return 0;
}
static int bi_datetime(Interp *it, int argc, Value *argv, Value *out) {
    (void)argv; bi_args(it, argc, 0, 0, "日時");
    time_t t = time(NULL); struct tm tmv;
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    char buf[64]; strftime(buf, sizeof buf, "%Y-%m-%d %H:%M:%S", &tmv);
    *out = v_str(it, buf); return 0;
}
static int bi_sleep(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "眠る");
    long long ms = want_int(it, argv[0], "毫秒");
    if (ms < 0) ms = 0;
    if (ms > 3600000) ms = 3600000;
    sleep_ms((int)ms); *out = v_null(); return 0;
}
static int bi_exit(Interp *it, int argc, Value *argv, Value *out) {
    (void)out; bi_args(it, argc, 0, 1, "終了");
    int code = argc ? (int)want_int(it, argv[0], "結束碼") : 0;
    fflush(NULL);
    exit(code);
    return 0;
}
static int bi_net_connect(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 2, 2, "接続");
    const char *host = want_str(it, argv[0], "主機");
    int port = (int)want_int(it, argv[1], "埠");
    *out = v_int((long long)waka_net_connect(host, port)); return 0;
}
static int bi_net_listen(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "聴く");
    int port = (int)want_int(it, argv[0], "埠");
    *out = v_int((long long)waka_net_listen(port)); return 0;
}
static int bi_net_accept(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "受ける");
    intptr_t h = (intptr_t)want_int(it, argv[0], "handle");
    *out = v_int((long long)waka_net_accept(h)); return 0;
}
static int bi_net_send(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 2, 2, "送信");
    intptr_t h = (intptr_t)want_int(it, argv[0], "handle");
    if (argv[1].type != V_STR) rt_error(it, 0, 0, "送信 的第二個參數必須是字串");
    int n = waka_net_send(h, argv[1].as.s->data, (int)argv[1].as.s->len);
    *out = v_int(n); return 0;
}
static int bi_net_recv(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 2, "受信");
    intptr_t h = (intptr_t)want_int(it, argv[0], "handle");
    int max = argc >= 2 ? (int)want_int(it, argv[1], "上限") : 4096;
    if (max < 1) max = 1;
    if (max > (1 << 20)) max = (1 << 20);
    char *buf = (char *)xmalloc((size_t)max);
    int n = waka_net_recv(h, buf, max);
    *out = (n > 0) ? v_str_len(it, buf, (size_t)n) : v_str(it, "");
    free(buf); return 0;
}
static int bi_net_close(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "閉じる");
    waka_net_close((intptr_t)want_int(it, argv[0], "handle"));
    *out = v_bool(1); return 0;
}
static int bi_charcode(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 2, "文字番号");
    const char *s = want_str(it, argv[0], "字串");
    int idx = argc >= 2 ? (int)want_int(it, argv[1], "索引") : 0;
    if (idx < 0) { *out = v_int(-1); return 0; }
    const char *p = utf8_at(s, (size_t)idx);
    if (!p) { *out = v_int(-1); return 0; }
    uint32_t cp; utf8_decode(p, &cp);
    *out = v_int((long long)cp);
    return 0;
}
static int bi_codechar(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "コード文字");
    long long cp = want_int(it, argv[0], "碼位");
    if (cp < 0 || cp > 0x10FFFF) { *out = v_str(it, ""); return 0; }
    char buf[5]; int n = utf8_encode((uint32_t)cp, buf);
    *out = v_str_len(it, buf, (size_t)n);
    return 0;
}
static int bi_raise(Interp *it, int argc, Value *argv, Value *out) {
    (void)out; bi_args(it, argc, 1, 1, "誤り");
    Buf b; buf_init(&b); value_format(it, &b, argv[0], 0);
    char *m = buf_take(&b);
    rt_error(it, 0, 0, "%s", m);
    free(m);
    return 0;
}

/* ---- 模組載入：取り込む〈「相對路徑.和」〉 ---- */
static int parse_source_text(const char *src, Block **out, char *err, size_t errsz);

static char *path_dirname_u8(const char *p) {
    if (!p) return xstrdup("");
    char *s = xstrdup(p);
    char *last = NULL;
    for (char *q = s; *q; q++) if (*q == '/' || *q == '\\') last = q;
    if (!last) { free(s); return xstrdup(""); }
    if (last == s) { last[1] = 0; return s; }
    *last = 0;
    return s;
}
static int path_is_abs_u8(const char *p) {
    if (!p || !*p) return 0;
    if (p[0] == '/' || p[0] == '\\') return 1;
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':') return 1;
    return 0;
}
static char *path_join_u8(const char *dir, const char *rel) {
    if (!dir || !*dir) return xstrdup(rel);
    if (path_is_abs_u8(rel)) return xstrdup(rel);
    size_t dl = strlen(dir);
    int slash = (dir[dl - 1] == '/' || dir[dl - 1] == '\\');
    size_t rl = strlen(rel);
    char *r = (char *)xmalloc(dl + (slash ? 0 : 1) + rl + 1);
    memcpy(r, dir, dl);
    size_t k = dl;
    if (!slash) r[k++] = '/';
    memcpy(r + k, rel, rl + 1);
    return r;
}
static char *path_abs_u8(const char *p) {
#ifdef _WIN32
    wchar_t *wp = u8_to_w(p);
    if (!wp) return xstrdup(p);
    wchar_t full[4096];
    DWORD n = GetFullPathNameW(wp, 4096, full, NULL);
    free(wp);
    if (n == 0 || n >= 4096) return xstrdup(p);
    char *r = w_to_u8(full);
    return r ? r : xstrdup(p);
#else
    return xstrdup(p);
#endif
}
static int bi_import(Interp *it, int argc, Value *argv, Value *out) {
    bi_args(it, argc, 1, 1, "取り込む");
    if (argv[0].type != V_STR) rt_error(it, 0, 0, "取り込む 需要檔案路徑字串");
    const char *rel = argv[0].as.s->data;
    const char *base = it->cur_file ? it->cur_file : "";
    char *dir = path_dirname_u8(base);
    char *joined = path_is_abs_u8(rel) ? xstrdup(rel) : path_join_u8(dir, rel);
    free(dir);
    char *abs = path_abs_u8(joined);
    for (int i = 0; i < it->n_imported; i++) {
        if (strcmp(it->imported[i], abs) == 0) { free(abs); free(joined); *out = v_null(); return 0; }
    }
    if (it->n_imported >= 256) { free(abs); free(joined); rt_error(it, 0, 0, "取り込む 的檔案數量超過上限"); }
    char *src = read_file_utf8(joined, NULL);
    if (!src) { rt_error(it, 0, 0, "無法讀取取り込む檔案：%s", joined); free(abs); free(joined); return 0; }
    char perr[1024]; perr[0] = 0;
    Block *b = NULL;
    if (parse_source_text(src, &b, perr, sizeof perr) != 0) {
        free(src); rt_error(it, 0, 0, "取り込む 檔案有語法錯誤（%s）：%s", joined, perr);
    }
    free(src);
    it->imported[it->n_imported++] = abs;
    const char *saved_file = it->cur_file;
    it->cur_file = abs;
    int saved_signal = it->signal;
    Value saved_ret = it->ret_val;
    it->signal = 0;
    exec_block(it, b, it->global);
    if (it->signal != 0) {
        it->signal = saved_signal; it->ret_val = saved_ret; it->cur_file = saved_file;
        rt_error(it, 0, 0, "取り込んだ檔案不能在最外層使用 返せ／抜けよ／続けよ");
    }
    it->signal = saved_signal; it->ret_val = saved_ret;
    it->cur_file = saved_file;
    free(joined);
    *out = v_null();
    return 0;
}
static int bi_current_file(Interp *it, int argc, Value *argv, Value *out) {
    (void)argv; bi_args(it, argc, 0, 0, "現在ファイル");
    *out = v_str(it, it->cur_file ? it->cur_file : "");
    return 0;
}

typedef struct Builtin { const char *name; BuiltinFn fn; } Builtin;
static const Builtin BUILTINS[] = {
    { "表示", bi_print }, { "印字", bi_write },
    { "文字列", bi_tostr }, { "字符串", bi_tostr },
    { "数値", bi_tonum }, { "数值", bi_tonum },
    { "整数", bi_toint }, { "小数", bi_tofloat }, { "浮動", bi_tofloat }, { "浮点", bi_tofloat },
    { "真偽", bi_tobool }, { "布尔", bi_tobool },
    { "種類", bi_type }, { "类型", bi_type },
    { "長さ", bi_len }, { "长度", bi_len }, { "バイト長", bi_bytelen }, { "字节长", bi_bytelen },
    { "押す", bi_push }, { "追加", bi_push }, { "取る", bi_pop }, { "弹出", bi_pop },
    { "挿す", bi_insert }, { "插入", bi_insert },
    { "消す", bi_delete }, { "删除", bi_delete },
    { "並べ替え", bi_sort }, { "排序", bi_sort }, { "逆順", bi_reverse }, { "反转", bi_reverse },
    { "鍵", bi_keys }, { "键", bi_keys }, { "値一覧", bi_values }, { "值列表", bi_values },
    { "有る", bi_has }, { "含有", bi_has },
    { "切り出し", bi_slice }, { "截取", bi_slice },
    { "分割", bi_split }, { "拆分", bi_split }, { "結合", bi_join }, { "合并", bi_join },
    { "置換", bi_replace }, { "替换", bi_replace },
    { "探す", bi_find }, { "查找", bi_find },
    { "含む", bi_contains }, { "包含", bi_contains },
    { "始まる", bi_startswith }, { "开头", bi_startswith },
    { "終わる", bi_endswith }, { "结尾", bi_endswith },
    { "整える", bi_trim }, { "修剪", bi_trim },
    { "大文字", bi_upper }, { "大写", bi_upper }, { "小文字", bi_lower }, { "小写", bi_lower },
    { "絶対値", bi_abs }, { "绝对值", bi_abs }, { "平方根", bi_sqrt }, { "切り上げ", bi_ceil },
    { "向上取整", bi_ceil }, { "切り捨て", bi_floor }, { "向下取整", bi_floor },
    { "丸め", bi_round }, { "四舍五入", bi_round }, { "最大", bi_max }, { "最小", bi_min },
    { "乱数", bi_rand }, { "随机", bi_rand }, { "乱数整数", bi_randint }, { "随机整数", bi_randint },
    { "読む", bi_read }, { "读取", bi_read },
    { "書く", bi_writefile }, { "写入", bi_writefile },
    { "追記", bi_append }, { "追加写入", bi_append },
    { "存在", bi_exists }, { "一覧", bi_listdir }, { "列表", bi_listdir },
    { "作る", bi_mkdir }, { "创建", bi_mkdir }, { "現在地", bi_cwd }, { "当前目录", bi_cwd },
    { "環境", bi_env }, { "环境", bi_env }, { "環境一覧", bi_envall }, { "环境列表", bi_envall },
    { "実行", bi_exec }, { "执行", bi_exec }, { "引数", bi_argv }, { "参数", bi_argv },
    { "時", bi_now }, { "时间", bi_now }, { "日時", bi_datetime }, { "日期时间", bi_datetime },
    { "眠る", bi_sleep }, { "睡眠", bi_sleep }, { "終了", bi_exit }, { "退出", bi_exit },
    { "接続", bi_net_connect }, { "连接", bi_net_connect },
    { "聴く", bi_net_listen }, { "监听", bi_net_listen },
    { "受ける", bi_net_accept }, { "接受", bi_net_accept },
    { "送信", bi_net_send }, { "发送", bi_net_send },
    { "受信", bi_net_recv }, { "接收", bi_net_recv },
    { "閉じる", bi_net_close },
    { "誤り", bi_raise }, { "错误", bi_raise },
    { "文字番号", bi_charcode }, { "字符编号", bi_charcode }, { "文字コード", bi_charcode },
    { "コード文字", bi_codechar }, { "码点字符", bi_codechar },
    { "取り込む", bi_import }, { "导入", bi_import }, { "引入", bi_import },
    { "現在ファイル", bi_current_file }, { "当前文件", bi_current_file },
    { NULL, NULL }
};
static int builtin_lookup(const char *name) {
    for (int i = 0; BUILTINS[i].name; i++)
        if (strcmp(BUILTINS[i].name, name) == 0) return i;
    return -1;
}
static int call_builtin(Interp *it, int id, int argc, Value *argv, Value *out) {
    if (id < 0 || !BUILTINS[id].name) return -1;
    return BUILTINS[id].fn(it, argc, argv, out);
}

/* ==========================================================================
 * 8. 初始化、解析入口、內嵌標準庫、命令列
 * ======================================================================== */

static int parse_source_text(const char *src, Block **out, char *err, size_t errsz) {
    Lexer lx; memset(&lx, 0, sizeof lx);
    lx.src = src; lx.len = strlen(src); lx.line = 1; lx.col = 1;
    if (lex_all(&lx) != 0) {
        snprintf(err, errsz, "%s", lx.err[0] ? lx.err : "詞法分析失敗");
        for (int i = 0; i < lx.ntoks; i++) free(lx.toks[i].text);
        free(lx.toks);
        return -1;
    }
    Parser p; memset(&p, 0, sizeof p);
    p.toks = lx.toks; p.ntoks = lx.ntoks; p.pos = 0;
    Block *b = parse_program(&p);
    if (p.failed) {
        snprintf(err, errsz, "%s", p.err[0] ? p.err : "語法分析失敗");
        for (int i = 0; i < lx.ntoks; i++) free(lx.toks[i].text);
        free(lx.toks);
        return -1;
    }
    for (int i = 0; i < lx.ntoks; i++) free(lx.toks[i].text);
    free(lx.toks);
    *out = b;
    return 0;
}

static int run_exec_source(Interp *it, const char *src, char *err, size_t errsz) {
    Block *b = NULL;
    if (parse_source_text(src, &b, err, errsz) != 0) return -1;
    if (run_block_guarded(it, b, it->global, 1) != 0) {
        snprintf(err, errsz, "%s", it->err_msg[0] ? it->err_msg : "執行失敗");
        return -1;
    }
    return 0;
}

/* 內嵌標準庫：以下字串以和華语言書寫，於啟動時由解釋器執行。 */
static const char *WAKA_STDLIB_SRC =
"※ ============================================================\n"
"※ 和華 標準庫 stdlib.waka\n"
"※ lead が 和華.c に埋め込み、起動時に実行する。\n"
"※ ここでは README に記載された語法と C 原語だけを使う。\n"
"※\n"
"※ 公開:\n"
"※   範囲〈a、b〉 / 範囲一〈b〉      整数リスト a..b-1\n"
"※   合計〈list〉 / 平均〈list〉 / 最大値〈list〉 / 最小値〈list〉\n"
"※   HTTP取得〈url〉                  GET、body 文字列を返す（失敗は空文字）\n"
"※   HTTP要求〈method、url、body、contentType〉  任意 method（Content-Length 付き）\n"
"※   HTTP応答〈conn、status、contentType、body〉  HTTP/1.1 応答を送信\n"
"※   JSON逃がす〈s〉                 JSON 文字列リテラル化（制御文字・引用符・逆斜線）\n"
"※   JSON解析〈s〉                   JSON 文字列 → 和華の値（辞・一覧・文字列・数値・真偽・無）\n"
"※   項目値〈obj、key、既定〉        辞から安全に取り出す\n"
"※   配列項目〈list、i、既定〉       一覧から安全に取り出す\n"
"※   十六進数〈s〉                   16 進文字列 → 整数\n"
"※\n"
"※ 制限: HTTP の応答は Content-Length 方式のみ対応。chunked 転送は未対応\n"
"※       （HTTP応答 は常に Content-Length を付けるので、本プロジェクト内では問題ない）。\n"
"※ ============================================================\n"
"\n"
"\n"
"※ ------------------------------------------------------------\n"
"※ 範囲: a 以上 b 未満の整数リスト。a >= b なら空リスト。\n"
"※ ------------------------------------------------------------\n"
"関数 範囲〈a、b〉 は\n"
"    値 結果 は 【】。\n"
"    もし a >= b ならば\n"
"        結果 を 返せ。\n"
"    終わり。\n"
"    値 i は a。\n"
"    繰り返し i < b の間\n"
"        結果 に 結果 + 【i】 を 入れよ。\n"
"        i に i + 1 を 入れよ。\n"
"    終わり。\n"
"    結果 を 返せ。\n"
"終わり。\n"
"\n"
"※ 単引数版: 0 以上 b 未満。\n"
"関数 範囲一〈b〉 は\n"
"    範囲〈0、b〉 を 返せ。\n"
"終わり。\n"
"\n"
"\n"
"※ ------------------------------------------------------------\n"
"※ 数値リストの小道具\n"
"※ ------------------------------------------------------------\n"
"関数 合計〈list〉 は\n"
"    値 s は 0。\n"
"    各 v を list について\n"
"        s に s + v を 入れよ。\n"
"    終わり。\n"
"    s を 返せ。\n"
"終わり。\n"
"\n"
"関数 平均〈list〉 は\n"
"    もし 長さ〈list〉 == 0 ならば\n"
"        0 を 返せ。\n"
"    終わり。\n"
"    合計〈list〉 / 長さ〈list〉 を 返せ。\n"
"終わり。\n"
"\n"
"関数 最大値〈list〉 は\n"
"    もし 長さ〈list〉 == 0 ならば\n"
"        0 を 返せ。\n"
"    終わり。\n"
"    値 m は list[0]。\n"
"    各 v を list について\n"
"        もし v > m ならば\n"
"            m に v を 入れよ。\n"
"        終わり。\n"
"    終わり。\n"
"    m を 返せ。\n"
"終わり。\n"
"\n"
"関数 最小値〈list〉 は\n"
"    もし 長さ〈list〉 == 0 ならば\n"
"        0 を 返せ。\n"
"    終わり。\n"
"    値 m は list[0]。\n"
"    各 v を list について\n"
"        もし v < m ならば\n"
"            m に v を 入れよ。\n"
"        終わり。\n"
"    終わり。\n"
"    m を 返せ。\n"
"終わり。\n"
"\n"
"\n"
"※ ------------------------------------------------------------\n"
"※ バイト切り出し〈s、n〉\n"
"※ UTF-8 文字列 s の先頭から n バイト以内（文字境界を壊さない）を返す。\n"
"※ 受信した body を Content-Length（バイト数）で切るために使う。\n"
"※ 文字列の切り出しはコードポイント単位なので、バイト長で二分探索する。\n"
"※ ------------------------------------------------------------\n"
"関数 バイト切り出し〈s、n〉 は\n"
"    もし n <= 0 ならば\n"
"        「」 を 返せ。\n"
"    終わり。\n"
"    もし バイト長〈s〉 <= n ならば\n"
"        s を 返せ。\n"
"    終わり。\n"
"    値 lo は 0。\n"
"    値 hi は 長さ〈s〉。\n"
"    繰り返し lo < hi の間\n"
"        値 mid は 切り捨て〈(lo + hi + 1) / 2〉。\n"
"        もし バイト長〈切り出し〈s、0、mid〉〉 <= n ならば\n"
"            lo に mid を 入れよ。\n"
"        そうでなければ\n"
"            hi に mid - 1 を 入れよ。\n"
"        終わり。\n"
"    終わり。\n"
"    切り出し〈s、0、lo〉 を 返せ。\n"
"終わり。\n"
"\n"
"\n"
"※ ------------------------------------------------------------\n"
"※ ヘッダ値〈header、name〉\n"
"※ HTTP ヘッダ塊（ステータス行を含む）から指定ヘッダの値を返す。\n"
"※ ヘッダ名は大文字小文字を区別しない。無ければ空文字。\n"
"※ ------------------------------------------------------------\n"
"関数 ヘッダ値〈header、name〉 は\n"
"    値 lines は 分割〈header、「\\r\\n」〉。\n"
"    値 target は 小文字〈name〉 + 「:」。\n"
"    各 line を lines について\n"
"        値 low は 小文字〈line〉。\n"
"        もし 始まる〈low、target〉 ならば\n"
"            整える〈切り出し〈line、長さ〈target〉〉〉 を 返せ。\n"
"        終わり。\n"
"    終わり。\n"
"    「」 を 返せ。\n"
"終わり。\n"
"\n"
"\n"
"※ ------------------------------------------------------------\n"
"※ HTTP要求〈method、url、body、contentType〉\n"
"※ http://host:port/path と http://host/path（port 省略時 80）に対応。\n"
"※ ヘッダ終端まで読み、Content-Length があればそのバイト数まで読む。\n"
"※ Content-Length が無ければ接続が閉じるまで読む。\n"
"※ Connection: close を送る。失敗（URL 不正・接続不可・応答なし）は空文字。\n"
"※ ------------------------------------------------------------\n"
"関数 HTTP要求〈method、url、body、contentType〉 は\n"
"    もし 始まる〈url、「http://」〉 == 偽 ならば\n"
"        「」 を 返せ。\n"
"    終わり。\n"
"    値 rest は 切り出し〈url、7〉。\n"
"    値 slash は 探す〈rest、「/」〉。\n"
"    値 hostport は rest。\n"
"    値 path は 「/」。\n"
"    もし slash >= 0 ならば\n"
"        hostport に 切り出し〈rest、0、slash〉 を 入れよ。\n"
"        path に 切り出し〈rest、slash〉 を 入れよ。\n"
"    そうでなければ\n"
"        値 qmark は 探す〈rest、「?」〉。\n"
"        もし qmark >= 0 ならば\n"
"            hostport に 切り出し〈rest、0、qmark〉 を 入れよ。\n"
"            path に 「/」 + 切り出し〈rest、qmark〉 を 入れよ。\n"
"        終わり。\n"
"    終わり。\n"
"    値 port は 80。\n"
"    値 host は hostport。\n"
"    値 colon は 探す〈hostport、「:」〉。\n"
"    もし colon >= 0 ならば\n"
"        host に 切り出し〈hostport、0、colon〉 を 入れよ。\n"
"        port に 整数〈切り出し〈hostport、colon + 1〉〉 を 入れよ。\n"
"    終わり。\n"
"    もし host == 「」 ならば\n"
"        「」 を 返せ。\n"
"    終わり。\n"
"\n"
"    ※ リクエスト行と共通ヘッダ\n"
"    値 req は 「」。\n"
"    req に method + 「 」 + path + 「 HTTP/1.1\\r\\n」 を 入れよ。\n"
"    req に req + 「Host: 」 + hostport + 「\\r\\n」 を 入れよ。\n"
"    req に req + 「User-Agent: Waka/1.0\\r\\n」 を 入れよ。\n"
"    req に req + 「Accept: */*\\r\\n」 を 入れよ。\n"
"    req に req + 「Connection: close\\r\\n」 を 入れよ。\n"
"\n"
"    ※ body がある場合、または POST 系は Content-Length を必ず付ける\n"
"    もし バイト長〈body〉 > 0 ならば\n"
"        値 ct は contentType。\n"
"        もし ct == 「」 ならば\n"
"            ct に 「application/octet-stream」 を 入れよ。\n"
"        終わり。\n"
"        req に req + 「Content-Length: 」 + 文字列〈バイト長〈body〉〉 + 「\\r\\n」 を 入れよ。\n"
"        req に req + 「Content-Type: 」 + ct + 「\\r\\n」 を 入れよ。\n"
"    そうでなければ\n"
"        もし method == 「POST」 || method == 「PUT」 || method == 「PATCH」 ならば\n"
"            req に req + 「Content-Length: 0\\r\\n」 を 入れよ。\n"
"        終わり。\n"
"    終わり。\n"
"    req に req + 「\\r\\n」 を 入れよ。\n"
"    ※ ヘッダの後ろに body 本体を付ける（Content-Length と一致させる）\n"
"    もし バイト長〈body〉 > 0 ならば\n"
"        req に req + body を 入れよ。\n"
"    終わり。\n"
"\n"
"    値 conn は 接続〈host、port〉。\n"
"    もし conn == 0 ならば\n"
"        「」 を 返せ。\n"
"    終わり。\n"
"    送信〈conn、req〉。\n"
"\n"
"    ※ ヘッダ終端「\\r\\n\\r\\n」まで読む（分割受信に耐える）\n"
"    値 raw は 「」。\n"
"    値 sep は -1。\n"
"    繰り返し 真 の間\n"
"        値 part は 受信〈conn〉。\n"
"        もし バイト長〈part〉 == 0 ならば\n"
"            抜けよ。\n"
"        終わり。\n"
"        raw に raw + part を 入れよ。\n"
"        sep に 探す〈raw、「\\r\\n\\r\\n」〉 を 入れよ。\n"
"        もし sep >= 0 ならば\n"
"            抜けよ。\n"
"        終わり。\n"
"    終わり。\n"
"    もし sep < 0 ならば\n"
"        閉じる〈conn〉。\n"
"        「」 を 返せ。\n"
"    終わり。\n"
"\n"
"    値 header は 切り出し〈raw、0、sep〉。\n"
"    値 bodyOut は 切り出し〈raw、sep + 4〉。\n"
"\n"
"    ※ Content-Length があれば、そのバイト数に達するまで追加受信\n"
"    値 clText は ヘッダ値〈header、「Content-Length」〉。\n"
"    値 cl は -1。\n"
"    もし clText != 「」 ならば\n"
"        cl に 整数〈clText〉 を 入れよ。\n"
"    終わり。\n"
"    もし cl >= 0 ならば\n"
"        繰り返し バイト長〈bodyOut〉 < cl の間\n"
"            値 more は 受信〈conn〉。\n"
"            もし バイト長〈more〉 == 0 ならば\n"
"                抜けよ。\n"
"            終わり。\n"
"            bodyOut に bodyOut + more を 入れよ。\n"
"        終わり。\n"
"        bodyOut に バイト切り出し〈bodyOut、cl〉 を 入れよ。\n"
"    そうでなければ\n"
"        ※ 長さ不明（Connection: close 前提）: 閉じるまで読む\n"
"        繰り返し 真 の間\n"
"            値 more2 は 受信〈conn〉。\n"
"            もし バイト長〈more2〉 == 0 ならば\n"
"                抜けよ。\n"
"            終わり。\n"
"            bodyOut に bodyOut + more2 を 入れよ。\n"
"        終わり。\n"
"    終わり。\n"
"    閉じる〈conn〉。\n"
"    bodyOut を 返せ。\n"
"終わり。\n"
"\n"
"\n"
"※ ------------------------------------------------------------\n"
"※ HTTP取得〈url〉: GET。本文（body）を文字列で返す。失敗は空文字。\n"
"※ ------------------------------------------------------------\n"
"関数 HTTP取得〈url〉 は\n"
"    HTTP要求〈「GET」、url、「」、「」〉 を 返せ。\n"
"終わり。\n"
"\n"
"\n"
"※ ------------------------------------------------------------\n"
"※ HTTP応答〈conn、status、contentType、body〉\n"
"※ status 例: 「200 OK」「404 Not Found」。conn は 受ける〈listener〉 の戻り値。\n"
"※ UTF-8、Content-Length はバイト長、Connection: close で送る。\n"
"※ ------------------------------------------------------------\n"
"関数 HTTP応答〈conn、status、contentType、body〉 は\n"
"    値 ct は contentType。\n"
"    もし ct == 「」 ならば\n"
"        ct に 「text/plain; charset=utf-8」 を 入れよ。\n"
"    終わり。\n"
"    値 head は 「」。\n"
"    head に 「HTTP/1.1 」 + status + 「\\r\\n」 を 入れよ。\n"
"    head に head + 「Content-Type: 」 + ct + 「\\r\\n」 を 入れよ。\n"
"    head に head + 「Content-Length: 」 + 文字列〈バイト長〈body〉〉 + 「\\r\\n」 を 入れよ。\n"
"    head に head + 「Connection: close\\r\\n」 を 入れよ。\n"
"    head に head + 「Cache-Control: no-store\\r\\n」 を 入れよ。\n"
"    head に head + 「Access-Control-Allow-Origin: *\\r\\n」 を 入れよ。\n"
"    head に head + 「\\r\\n」 を 入れよ。\n"
"    送信〈conn、head + body〉。\n"
"    返せ。\n"
"終わり。\n"
"\n"
"\n"
"※ ------------------------------------------------------------\n"
"※ JSON 支援\n"
"※ ------------------------------------------------------------\n"
"※ 1 コードポイントを JSON のエスケープに変換（不要ならそのまま返す）。\n"
"※ 制御文字（U+0001..U+001F）は呼び出し側で \\u00XX に変換する。\n"
"関数 JSON一文字〈ch〉 は\n"
"    もし ch == 「\"」 ならば\n"
"        「\\\\\\\"」 を 返せ。\n"
"    終わり。\n"
"    もし ch == 「\\\\」 ならば\n"
"        「\\\\\\\\」 を 返せ。\n"
"    終わり。\n"
"    もし ch == 「\\n」 ならば\n"
"        「\\\\n」 を 返せ。\n"
"    終わり。\n"
"    もし ch == 「\\r」 ならば\n"
"        「\\\\r」 を 返せ。\n"
"    終わり。\n"
"    もし ch == 「\\t」 ならば\n"
"        「\\\\t」 を 返せ。\n"
"    終わり。\n"
"    もし ch == 「\\u0008」 ならば\n"
"        「\\\\b」 を 返せ。\n"
"    終わり。\n"
"    もし ch == 「\\u000c」 ならば\n"
"        「\\\\f」 を 返せ。\n"
"    終わり。\n"
"    ch を 返せ。\n"
"終わり。\n"
"\n"
"※ U+0001..U+001F（NUL は C 文字列に現れないため除外）\n"
"関数 制御文字一覧〈〉 は\n"
"    【「\\u0001」、「\\u0002」、「\\u0003」、「\\u0004」、「\\u0005」、「\\u0006」、「\\u0007」、「\\u0008」、「\\t」、「\\n」、「\\u000b」、「\\u000c」、「\\r」、「\\u000e」、「\\u000f」、\n"
"     「\\u0010」、「\\u0011」、「\\u0012」、「\\u0013」、「\\u0014」、「\\u0015」、「\\u0016」、「\\u0017」、「\\u0018」、「\\u0019」、「\\u001a」、「\\u001b」、「\\u001c」、「\\u001d」、「\\u001e」、「\\u001f」】 を 返せ。\n"
"終わり。\n"
"\n"
"※ 制御文字一覧と同じ並びのエスケープ表\n"
"関数 エスケープ一覧〈〉 は\n"
"    【「\\\\u0001」、「\\\\u0002」、「\\\\u0003」、「\\\\u0004」、「\\\\u0005」、「\\\\u0006」、「\\\\u0007」、「\\\\u0008」、「\\\\u0009」、「\\\\u000a」、「\\\\u000b」、「\\\\u000c」、「\\\\u000d」、「\\\\u000e」、「\\\\u000f」、\n"
"     「\\\\u0010」、「\\\\u0011」、「\\\\u0012」、「\\\\u0013」、「\\\\u0014」、「\\\\u0015」、「\\\\u0016」、「\\\\u0017」、「\\\\u0018」、「\\\\u0019」、「\\\\u001a」、「\\\\u001b」、「\\\\u001c」、「\\\\u001d」、「\\\\u001e」、「\\\\u001f」】 を 返せ。\n"
"終わり。\n"
"\n"
"※ ch が制御文字なら 0..30 の位置、そうでなければ -1。\n"
"関数 制御文字番号〈ch〉 は\n"
"    値 i は 0。\n"
"    各 c を 制御文字一覧〈〉 について\n"
"        もし c == ch ならば\n"
"            i を 返せ。\n"
"        終わり。\n"
"        i に i + 1 を 入れよ。\n"
"    終わり。\n"
"    -1 を 返せ。\n"
"終わり。\n"
"\n"
"※ 文字列を JSON の文字列リテラル（前後の \" を含む）にする。\n"
"※ 例: JSON逃がす〈「a\"b\\n」〉 → 「\"a\\\"b\\n\"」（実際の出力はエスケープ済み）。\n"
"※ 数値・真偽値・無 など非文字列を渡した場合は 文字列〈s〉 してから処理する。\n"
"関数 JSON逃がす〈s〉 は\n"
"    値 t は 文字列〈s〉。\n"
"    値 out は 「」。\n"
"    値 i は 0。\n"
"    値 n は 長さ〈t〉。\n"
"    繰り返し i < n の間\n"
"        値 ch は 切り出し〈t、i、1〉。\n"
"        値 esc は JSON一文字〈ch〉。\n"
"        もし esc != ch ならば\n"
"            out に out + esc を 入れよ。\n"
"        そうでなければ\n"
"            値 idx は 制御文字番号〈ch〉。\n"
"            もし idx >= 0 ならば\n"
"                out に out + エスケープ一覧〈〉[idx] を 入れよ。\n"
"            そうでなければ\n"
"                out に out + ch を 入れよ。\n"
"            終わり。\n"
"        終わり。\n"
"        i に i + 1 を 入れよ。\n"
"    終わり。\n"
"    「\"」 + out + 「\"」 を 返せ。\n"
"終わり。\n"
"\n"
"\n"
"※ ------------------------------------------------------------\n"
"※ JSON 解析\n"
"※ JSON解析〈s〉 は JSON 文字列を 和華の値に変換する。\n"
"※   オブジェクト → 辞 / 配列 → 一覧 / 文字列 → 文字列 / 数値 → 数値\n"
"※   true → 真 / false → 偽 / null → 無\n"
"※ 解析できない場合は 無 を返す（誤り は投げない）。\n"
"※ \\uXXXX は ASCII（U+0000..U+007F）のみ復元する。それ以外は「?」。\n"
"※ 本プロジェクトの HTTP応答（JSON逃がす 使用、UTF-8 生バイト）は完全に往復できる。\n"
"※ 內部の狀態は 一覧 st = 【位置、文字列】。位置は st[0] を書き換えて共有する。\n"
"※ ------------------------------------------------------------\n"
"\n"
"関数 十六進数〈s〉 は\n"
"    値 t は 小文字〈整える〈s〉〉。\n"
"    値 hex は 「0123456789abcdef」。\n"
"    値 n は 0。\n"
"    値 i は 0。\n"
"    繰り返し i < 長さ〈t〉 の間\n"
"        値 d は 探す〈hex、t[i]〉。\n"
"        もし d < 0 ならば\n"
"            抜けよ。\n"
"        終わり。\n"
"        n に n * 16 + d を 入れよ。\n"
"        i に i + 1 を 入れよ。\n"
"    終わり。\n"
"    n を 返せ。\n"
"終わり。\n"
"\n"
"※ U+0020..U+007E の並び（コードポイント - 32 で引く）\n"
"関数 ASCII表〈〉 は\n"
"    「 !\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\\\]^_`abcdefghijklmnopqrstuvwxyz{|}~」 を 返せ。\n"
"終わり。\n"
"\n"
"関数 コード点文字〈code〉 は\n"
"    もし code >= 1 && code <= 31 ならば\n"
"        制御文字一覧〈〉[code - 1] を 返せ。\n"
"    終わり。\n"
"    もし code >= 32 && code <= 126 ならば\n"
"        ASCII表〈〉[code - 32] を 返せ。\n"
"    終わり。\n"
"    「?」 を 返せ。\n"
"終わり。\n"
"\n"
"※ JSON の \"\\n\" など 1 文字エスケープを復元する。\n"
"関数 JSON復元〈e〉 は\n"
"    もし e == 「n」 ならば\n"
"        「\\n」 を 返せ。\n"
"    終わり。\n"
"    もし e == 「r」 ならば\n"
"        「\\r」 を 返せ。\n"
"    終わり。\n"
"    もし e == 「t」 ならば\n"
"        「\\t」 を 返せ。\n"
"    終わり。\n"
"    もし e == 「b」 ならば\n"
"        「\\u0008」 を 返せ。\n"
"    終わり。\n"
"    もし e == 「f」 ならば\n"
"        「\\u000c」 を 返せ。\n"
"    終わり。\n"
"    もし e == 「/」 ならば\n"
"        「/」 を 返せ。\n"
"    終わり。\n"
"    e を 返せ。\n"
"終わり。\n"
"\n"
"関数 JSON空白飛ばし〈st〉 は\n"
"    値 t は st[1]。\n"
"    値 p は st[0]。\n"
"    繰り返し p >= 0 && p < 長さ〈t〉 の間\n"
"        値 c は t[p]。\n"
"        もし c == 「 」 || c == 「\\t」 || c == 「\\n」 || c == 「\\r」 ならば\n"
"            p に p + 1 を 入れよ。\n"
"        そうでなければ\n"
"            抜けよ。\n"
"        終わり。\n"
"    終わり。\n"
"    st[0] に p を 入れよ。\n"
"    返せ。\n"
"終わり。\n"
"\n"
"関数 JSON読み文字列〈st〉 は\n"
"    値 t は st[1]。\n"
"    値 i は st[0] + 1。\n"
"    値 out は 「」。\n"
"    繰り返し i < 長さ〈t〉 の間\n"
"        値 c は t[i]。\n"
"        もし c == 「\"」 ならば\n"
"            st[0] に i + 1 を 入れよ。\n"
"            out を 返せ。\n"
"        終わり。\n"
"        もし c == 「\\\\」 ならば\n"
"            i に i + 1 を 入れよ。\n"
"            もし i < 長さ〈t〉 ならば\n"
"                値 e は t[i]。\n"
"                もし e == 「u」 ならば\n"
"                    もし i + 4 < 長さ〈t〉 ならば\n"
"                        値 code は 十六進数〈切り出し〈t、i + 1、4〉〉。\n"
"                        out に out + コード点文字〈code〉 を 入れよ。\n"
"                        i に i + 4 を 入れよ。\n"
"                    そうでなければ\n"
"                        i に i + 5 を 入れよ。\n"
"                    終わり。\n"
"                そうでなければ\n"
"                    out に out + JSON復元〈e〉 を 入れよ。\n"
"                終わり。\n"
"            終わり。\n"
"        そうでなければ\n"
"            out に out + c を 入れよ。\n"
"        終わり。\n"
"        i に i + 1 を 入れよ。\n"
"    終わり。\n"
"    ※ 閉じ引用符が無い: 不正\n"
"    st[0] に -1 を 入れよ。\n"
"    out を 返せ。\n"
"終わり。\n"
"\n"
"関数 JSON読み原子〈st〉 は\n"
"    値 t は st[1]。\n"
"    値 p は st[0]。\n"
"    もし 始まる〈切り出し〈t、p〉、「true」〉 ならば\n"
"        st[0] に p + 4 を 入れよ。\n"
"        真 を 返せ。\n"
"    終わり。\n"
"    もし 始まる〈切り出し〈t、p〉、「false」〉 ならば\n"
"        st[0] に p + 5 を 入れよ。\n"
"        偽 を 返せ。\n"
"    終わり。\n"
"    もし 始まる〈切り出し〈t、p〉、「null」〉 ならば\n"
"        st[0] に p + 4 を 入れよ。\n"
"        無 を 返せ。\n"
"    終わり。\n"
"    値 digits は 「0123456789」。\n"
"    値 start は p。\n"
"    値 i は p。\n"
"    もし i < 長さ〈t〉 ならば\n"
"        もし t[i] == 「-」 ならば\n"
"            i に i + 1 を 入れよ。\n"
"        終わり。\n"
"    終わり。\n"
"    繰り返し i < 長さ〈t〉 の間\n"
"        値 c は t[i]。\n"
"        もし 含む〈digits、c〉 || c == 「.」 || c == 「e」 || c == 「E」 || c == 「+」 || c == 「-」 ならば\n"
"            i に i + 1 を 入れよ。\n"
"        そうでなければ\n"
"            抜けよ。\n"
"        終わり。\n"
"    終わり。\n"
"    もし i == start ならば\n"
"        ※ 数値でも true/false/null でもない: 不正\n"
"        st[0] に -1 を 入れよ。\n"
"        無 を 返せ。\n"
"    終わり。\n"
"    st[0] に i を 入れよ。\n"
"    数値〈切り出し〈t、start、i - start〉〉 を 返せ。\n"
"終わり。\n"
"\n"
"関数 JSON読み値〈st〉 は\n"
"    値 t は st[1]。\n"
"    値 p は st[0]。\n"
"    もし p >= 長さ〈t〉 ならば\n"
"        無 を 返せ。\n"
"    終わり。\n"
"    値 c は t[p]。\n"
"    もし c == 「{」 ならば\n"
"        JSON読み対象〈st〉 を 返せ。\n"
"    終わり。\n"
"    もし c == 「[」 ならば\n"
"        JSON読み配列〈st〉 を 返せ。\n"
"    終わり。\n"
"    もし c == 「\"」 ならば\n"
"        JSON読み文字列〈st〉 を 返せ。\n"
"    終わり。\n"
"    JSON読み原子〈st〉 を 返せ。\n"
"終わり。\n"
"\n"
"関数 JSON読み配列〈st〉 は\n"
"    st[0] に st[0] + 1 を 入れよ。\n"
"    JSON空白飛ばし〈st〉。\n"
"    値 out は 【】。\n"
"    値 t は st[1]。\n"
"    もし st[0] < 長さ〈t〉 ならば\n"
"        もし t[st[0]] == 「]」 ならば\n"
"            st[0] に st[0] + 1 を 入れよ。\n"
"            out を 返せ。\n"
"        終わり。\n"
"    終わり。\n"
"    値 closed は 偽。\n"
"    繰り返し 真 の間\n"
"        JSON空白飛ばし〈st〉。\n"
"        値 v は JSON読み値〈st〉。\n"
"        もし st[0] < 0 ならば\n"
"            抜けよ。\n"
"        終わり。\n"
"        out に out + 【v】 を 入れよ。\n"
"        JSON空白飛ばし〈st〉。\n"
"        もし st[0] >= 長さ〈t〉 ならば\n"
"            抜けよ。\n"
"        終わり。\n"
"        値 c は t[st[0]]。\n"
"        もし c == 「,」 ならば\n"
"            st[0] に st[0] + 1 を 入れよ。\n"
"        そうでなければ\n"
"            もし c == 「]」 ならば\n"
"                st[0] に st[0] + 1 を 入れよ。\n"
"                closed に 真 を 入れよ。\n"
"            そうでなければ\n"
"                st[0] に -1 を 入れよ。\n"
"            終わり。\n"
"            抜けよ。\n"
"        終わり。\n"
"    終わり。\n"
"    もし closed == 偽 && st[0] >= 0 ならば\n"
"        st[0] に -1 を 入れよ。\n"
"    終わり。\n"
"    out を 返せ。\n"
"終わり。\n"
"\n"
"関数 JSON読み対象〈st〉 は\n"
"    st[0] に st[0] + 1 を 入れよ。\n"
"    JSON空白飛ばし〈st〉。\n"
"    値 out は 辞【】。\n"
"    値 t は st[1]。\n"
"    もし st[0] < 長さ〈t〉 ならば\n"
"        もし t[st[0]] == 「}」 ならば\n"
"            st[0] に st[0] + 1 を 入れよ。\n"
"            out を 返せ。\n"
"        終わり。\n"
"    終わり。\n"
"    値 closed は 偽。\n"
"    繰り返し 真 の間\n"
"        JSON空白飛ばし〈st〉。\n"
"        もし st[0] >= 長さ〈t〉 ならば\n"
"            抜けよ。\n"
"        終わり。\n"
"        もし t[st[0]] != 「\"」 ならば\n"
"            st[0] に -1 を 入れよ。\n"
"            抜けよ。\n"
"        終わり。\n"
"        値 key は JSON読み文字列〈st〉。\n"
"        もし st[0] < 0 ならば\n"
"            抜けよ。\n"
"        終わり。\n"
"        JSON空白飛ばし〈st〉。\n"
"        もし st[0] >= 長さ〈t〉 ならば\n"
"            抜けよ。\n"
"        終わり。\n"
"        もし t[st[0]] != 「:」 ならば\n"
"            st[0] に -1 を 入れよ。\n"
"            抜けよ。\n"
"        終わり。\n"
"        st[0] に st[0] + 1 を 入れよ。\n"
"        JSON空白飛ばし〈st〉。\n"
"        値 v は JSON読み値〈st〉。\n"
"        もし st[0] < 0 ならば\n"
"            抜けよ。\n"
"        終わり。\n"
"        out[key] に v を 入れよ。\n"
"        JSON空白飛ばし〈st〉。\n"
"        もし st[0] >= 長さ〈t〉 ならば\n"
"            抜けよ。\n"
"        終わり。\n"
"        値 c は t[st[0]]。\n"
"        もし c == 「,」 ならば\n"
"            st[0] に st[0] + 1 を 入れよ。\n"
"        そうでなければ\n"
"            もし c == 「}」 ならば\n"
"                st[0] に st[0] + 1 を 入れよ。\n"
"                closed に 真 を 入れよ。\n"
"            そうでなければ\n"
"                st[0] に -1 を 入れよ。\n"
"            終わり。\n"
"            抜けよ。\n"
"        終わり。\n"
"    終わり。\n"
"    もし closed == 偽 && st[0] >= 0 ならば\n"
"        st[0] に -1 を 入れよ。\n"
"    終わり。\n"
"    out を 返せ。\n"
"終わり。\n"
"\n"
"※ JSON解析: 文字列 → 値。空文字や不正なら 無。\n"
"関数 JSON解析〈s〉 は\n"
"    もし 種類〈s〉 != 「文字列」 ならば\n"
"        無 を 返せ。\n"
"    終わり。\n"
"    値 st は 【0、s】。\n"
"    JSON空白飛ばし〈st〉。\n"
"    もし st[0] >= 長さ〈s〉 ならば\n"
"        無 を 返せ。\n"
"    終わり。\n"
"    値 v は JSON読み値〈st〉。\n"
"    JSON空白飛ばし〈st〉。\n"
"    もし st[0] < 0 || st[0] != 長さ〈s〉 ならば\n"
"        無 を 返せ。\n"
"    終わり。\n"
"    v を 返せ。\n"
"終わり。\n"
"\n"
"\n"
"※ ------------------------------------------------------------\n"
"※ 安全アクセス\n"
"※ ------------------------------------------------------------\n"
"※ 辞 obj に key があれば obj[key]、無ければ 既定。\n"
"関数 項目値〈obj、key、既定〉 は\n"
"    もし 有る〈obj、key〉 ならば\n"
"        obj[key] を 返せ。\n"
"    終わり。\n"
"    既定 を 返せ。\n"
"終わり。\n"
"\n"
"※ 一覧 list の i 番目（範囲外なら 既定）。\n"
"関数 配列項目〈list、i、既定〉 は\n"
"    もし i >= 0 && i < 長さ〈list〉 ならば\n"
"        list[i] を 返せ。\n"
"    終わり。\n"
"    既定 を 返せ。\n"
"終わり。\n"
;

static int interp_init(Interp *it, int ui_mode, const char *source_path, char **script_args, int script_argc) {
    memset(it, 0, sizeof *it);
    it->ui_mode = ui_mode;
    it->source_path = source_path;
    it->cur_file = source_path;
    it->script_args = script_args;
    it->script_argc = script_argc;
    it->gc_threshold = 8 * 1024 * 1024;
    it->signal = 0;
    it->ret_val = v_null();
    it->global = env_new(it, NULL);
    it->cur_env = it->global;
    env_define(it, it->global, "入力値", v_str(it, ""), 0);
    env_define(it, it->global, "切替値", v_str(it, "偽"), 0);
    srand((unsigned)time(NULL) ^ (unsigned)(uintptr_t)it);
    waka_net_init();
    it->ui_cb.ctx = it;
    it->ui_cb.eval_text = ui_eval_text_cb;
    it->ui_cb.run_handler = ui_run_handler_cb;
    it->ui_cb.report_error = ui_report_error_cb;
    return 0;
}

static int interp_load_stdlib(Interp *it, char *err, size_t errsz) {
    int rc = run_exec_source(it, WAKA_STDLIB_SRC, err, errsz);
    it->stdlib_loaded = (rc == 0);
    return rc;
}
/* 找第 n 個「目前可見」的按鈕（深度優先、文件順序）。
   條件組（UI_COND）隱藏時，其子樹裡的按鈕不算；這樣 headless --押す 的編號
   與使用者眼前看到的按鈕順序一致。 */
static UiNode *find_nth_button(Interp *it, UiNode *n, int *counter, int want) {
    if (!n) return NULL;
    if (n->kind == UI_COND) {
        int show = 0;
        if (n->expr) {
            char *s = ui_eval_text_cb(it, n->expr);
            if (s) {
                show = (strcmp(s, "真") == 0 || strcmp(s, "1") == 0 || strcmp(s, "true") == 0);
                free(s);
            }
        }
        if (!show) return NULL;
    }
    if (n->kind == UI_BUTTON) {
        if (*counter == want) return n;
        (*counter)++;
    }
    for (int i = 0; i < n->child_count; i++) {
        UiNode *r = find_nth_button(it, n->children[i], counter, want);
        if (r) return r;
    }
    return NULL;
}

static void print_usage(const char *prog) {
    printf("和華（Waka）— 中日雙語關鍵詞的單檔语言\n\n");
    printf("用法：\n");
    printf("  %s                               開啟瀏覽器（預設空白頁 about:blank）\n", prog);
    printf("  %s 画面 [頁面.和]                開啟瀏覽器；省略頁面即空白頁\n", prog);
    printf("  %s 檔案.和                       執行程式\n", prog);
    printf("  %s 実行 檔案.和 [參數...]        同上\n", prog);
    printf("  %s 撮影 空白 輸出.bmp            無頭渲染空白瀏覽器（測試／截圖）\n", prog);
    printf("  %s 撮影 頁面.和 輸出.bmp [--押す N]  無頭渲染指定頁面\n", prog);
    printf("  %s --help                        顯示本說明\n", prog);
    printf("\n英文子命令 run / ui / shot、選項 --press N 也可用。\n");
    printf("範例：%s 例/01_基本と算術.和\n", prog);
}

static int parse_press_list(const char *s, int *out, int max) {
    int n = 0; const char *p = s;
    while (*p && n < max) {
        while (*p == ' ' || *p == ',') p++;
        if (!*p) break;
        char *end = NULL; long v = strtol(p, &end, 10);
        if (end == p) return -1;
        out[n++] = (int)v; p = end;
        while (*p == ' ' || *p == ',') p++;
        if (*p && *p != ',') return -1;
    }
    return n;
}

static int waka_main(int argc, char **argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *prog = (argc > 0 && argv[0]) ? argv[0] : "和華";
    int mode = 0; /* 0=run 1=ui 2=shot */
    const char *file = NULL, *shot_path = NULL;
    int arg_start = 1;
    int blank = 0; /* 預設空白瀏覽器（about:blank） */
    int presses[32]; int press_count = 0; int press_bad = 0;
    if (argc < 2) {
        mode = 1; blank = 1;
    } else if (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "助") == 0) {
        print_usage(prog); return 0;
    } else if (strcmp(argv[1], "--version") == 0) {
        printf("和華 0.1.0\n"); return 0;
    } else if (strcmp(argv[1], "実行") == 0 || strcmp(argv[1], "run") == 0) {
        mode = 0;
        if (argc < 3) { fprintf(stderr, "和華: 実行 需要檔案\n"); return 2; }
        file = argv[2]; arg_start = 3;
    } else if (strcmp(argv[1], "画面") == 0 || strcmp(argv[1], "ui") == 0) {
        mode = 1;
        if (argc < 3) { blank = 1; arg_start = 2; }
        else {
            const char *p = argv[2];
            if (strcmp(p, "空白") == 0 || strcmp(p, "blank") == 0 || strcmp(p, "about:blank") == 0 ||
                strcmp(p, "--blank") == 0 || strcmp(p, "--空白") == 0) { blank = 1; arg_start = 3; }
            else { file = p; arg_start = 3; }
        }
    } else if (strcmp(argv[1], "撮影") == 0 || strcmp(argv[1], "shot") == 0) {
        mode = 2;
        if (argc < 4) { fprintf(stderr, "和華: 撮影 需要頁面檔案（或「空白」）與輸出 BMP\n"); return 2; }
        const char *p = argv[2];
        if (strcmp(p, "空白") == 0 || strcmp(p, "blank") == 0 || strcmp(p, "about:blank") == 0 ||
            strcmp(p, "--blank") == 0 || strcmp(p, "--空白") == 0) { blank = 1; }
        else file = p;
        shot_path = argv[3]; arg_start = 4;
    } else if (argv[1][0] == '-') {
        fprintf(stderr, "和華: 不認識的選項 %s\n", argv[1]); return 2;
    } else {
        mode = 0; file = argv[1]; arg_start = 2;
    }
    /* 解析 --押す / --press（可出現在檔案後任何位置），其余作為腳本參數 */
    char **sargs = (char **)xcalloc((size_t)(argc + 1), sizeof(char *));
    int sargc = 0;
    for (int i = arg_start; i < argc; i++) {
        if (strcmp(argv[i], "--押す") == 0 || strcmp(argv[i], "--press") == 0 || strcmp(argv[i], "-p") == 0) {
            if (i + 1 >= argc) { press_bad = 1; break; }
            int got = parse_press_list(argv[++i], presses + press_count, 32 - press_count);
            if (got < 0) { press_bad = 1; break; }
            press_count += got;
        } else sargs[sargc++] = argv[i];
    }
    if (press_bad) { fprintf(stderr, "和華: --押す 需要按鈕編號（如 --押す 0）\n"); return 2; }
    if (press_count > 0 && mode != 2) { fprintf(stderr, "和華: --押す 只能和 撮影 一起使用\n"); return 2; }
    if (blank && press_count > 0) { fprintf(stderr, "和華: 空白頁沒有按鈕，不能使用 --押す\n"); return 2; }

    /* 預設空白瀏覽器：不啟動解釋器、不載入任何應用；瀏覽器只是一個空白頁 +
       about:blank 網址。若使用者自行提供 .和 頁面，才走下面的頁面執行路徑。 */
    if (blank) {
        UiPage *page = ui_page_new("", 1120, 720, "about:blank");
        if (!page) { fprintf(stderr, "和華: 無法建立空白頁\n"); return 1; }
        if (mode == 2) {
            if (ui_page_render_bmp(page, shot_path) != 0) {
                fprintf(stderr, "和華: 無法輸出 BMP：%s\n", shot_path);
                return 1;
            }
            printf("已渲染：%s\n", shot_path);
            ui_page_free(page);
            return 0;
        }
        int rc = ui_page_run(page);
        ui_page_free(page);
        return rc;
    }

    size_t flen = 0;
    char *src = read_file_utf8(file, &flen);
    if (!src) { fprintf(stderr, "和華: 無法讀取檔案「%s」\n", file); return 2; }
    Interp it;
    interp_init(&it, mode != 0, file, sargs, sargc);
    char err[2400]; err[0] = 0;
    if (interp_load_stdlib(&it, err, sizeof err) != 0) {
        fprintf(stderr, "和華: 標準庫載入失敗：%s\n", err);
        free(src); return 1;
    }
    if (run_exec_source(&it, src, err, sizeof err) != 0) {
        fprintf(stderr, "和華: %s: %s\n", file, err);
        free(src); return 1;
    }
    free(src);
    if (mode == 0) {
        if (it.ui) { fprintf(stderr, "和華: 頁面只能在 画面／撮影 模式下開啟\n"); return 1; }
        return 0;
    }
    if (!it.ui) { fprintf(stderr, "和華: %s: 沒有「画面 ... を 開く」頁面\n", file); return 1; }
    if (it.ui_depth != 1) { fprintf(stderr, "和華: %s: 有 UI 容器未關閉（請用「... を 閉じる。」）\n", file); return 1; }
    if (mode == 2) {
        for (int i = 0; i < press_count; i++) {
            int counter = 0;
            UiNode *btn = find_nth_button(&it, it.ui->root, &counter, presses[i]);
            if (!btn) { fprintf(stderr, "和華: 找不到第 %d 個按鈕（共 %d 個）\n", presses[i], counter); return 1; }
            if (!btn->handler) { fprintf(stderr, "和華: 第 %d 個按鈕沒有事件處理\n", presses[i]); return 1; }
            if (ui_run_handler_cb(&it, btn->handler, NULL) != 0) {
                fprintf(stderr, "和華: 按鈕事件失敗：%s\n", it.err_msg);
                return 1;
            }
        }
        if (ui_page_render_bmp(it.ui, shot_path) != 0) {
            fprintf(stderr, "和華: 無法輸出 BMP：%s\n", shot_path);
            return 1;
        }
        printf("已渲染：%s\n", shot_path);
        return 0;
    }
    int rc = ui_page_run(it.ui);
    return rc;
}

#ifdef _WIN32
int wmain(int argc, wchar_t **wargv) {
    char **argv = (char **)xcalloc((size_t)argc + 1, sizeof(char *));
    for (int i = 0; i < argc; i++) argv[i] = w_to_u8(wargv[i]);
    int rc = waka_main(argc, argv);
    for (int i = 0; i < argc; i++) free(argv[i]);
    free(argv);
    return rc;
}
#else
int main(int argc, char **argv) { return waka_main(argc, argv); }
#endif

/* ==== WAKA_APPEND_MARKER ==== */


/* ==========================================================================
 * 內嵌模組 A：Win32 Winsock TCP 原語（原 net_win32.c）
 * ======================================================================== */
/* 和華網絡原語 — Win32 Winsock2 實作（由 net-engineer 實作）
 *
 * 設計要點：
 *   - 只做阻塞式 TCP 原語；HTTP 由和華標準庫／作品用這些原語實作。
 *   - handle 就是 SOCKET 轉成 intptr_t；0 表示失敗。Windows 的 socket handle
 *     不會是 0，所以 0 可以安全當成「無效」。
 *   - 全部失敗路徑都 closesocket，不泄漏；所有 API 對無效 handle／參數都不 crash。
 *   - waka_net_init 用參考計數，可重複呼叫；對應的 cleanup 配對呼叫即可。
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>


/* 0 = Winsock 未啟用；>0 = 已啟用（每次成功 init +1，cleanup -1）。 */
static volatile LONG g_wsa_refs = 0;

int waka_net_init(void)
{
    WSADATA wsa;

    if (InterlockedCompareExchange(&g_wsa_refs, 0, 0) == 0) {
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            return -1;
        }
    }
    InterlockedIncrement(&g_wsa_refs);
    return 0;
}

void waka_net_cleanup(void)
{
    for (;;) {
        LONG cur = InterlockedCompareExchange(&g_wsa_refs, 0, 0);
        if (cur <= 0) {
            return;
        }
        if (InterlockedCompareExchange(&g_wsa_refs, cur - 1, cur) == cur) {
            if (cur == 1) {
                WSACleanup();
            }
            return;
        }
    }
}

/* 檢查 handle 是否為有效 socket。0（及負值）一律視為無效。 */
static int waka_net_valid(intptr_t handle)
{
    return handle > 0;
}

intptr_t waka_net_listen(int port)
{
    SOCKET s;
    BOOL reuse = TRUE;
    struct sockaddr_in addr;
    int rc;

    if (port <= 0 || port > 65535) {
        return 0;
    }

    s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        return 0;
    }

    /* 允許快速重啟（TIME_WAIT 不阻擋重新監聽）。 */
    (void)setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, (int)sizeof(reuse));

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((u_short)port);

    rc = bind(s, (struct sockaddr *)&addr, (int)sizeof(addr));
    if (rc != 0) {
        closesocket(s);
        return 0;
    }

    rc = listen(s, SOMAXCONN);
    if (rc != 0) {
        closesocket(s);
        return 0;
    }

    return (intptr_t)s;
}

intptr_t waka_net_accept(intptr_t listener)
{
    SOCKET s;
    SOCKET c;
    struct sockaddr_in addr;
    int addrlen = (int)sizeof(addr);

    if (!waka_net_valid(listener)) {
        return 0;
    }

    s = (SOCKET)listener;
    memset(&addr, 0, sizeof(addr));
    c = accept(s, (struct sockaddr *)&addr, &addrlen);
    if (c == INVALID_SOCKET) {
        return 0;
    }
    return (intptr_t)c;
}

intptr_t waka_net_connect(const char *host, int port)
{
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    struct addrinfo *p;
    char portstr[16];
    SOCKET s = INVALID_SOCKET;
    int rc;

    if (host == NULL || host[0] == '\0' || port <= 0 || port > 65535) {
        return 0;
    }

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;          /* IPv4（localhost -> 127.0.0.1） */
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    snprintf(portstr, sizeof(portstr), "%d", port);

    rc = getaddrinfo(host, portstr, &hints, &res);
    if (rc != 0 || res == NULL) {
        return 0;
    }

    for (p = res; p != NULL; p = p->ai_next) {
        s = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (s == INVALID_SOCKET) {
            continue;
        }
        if (connect(s, p->ai_addr, (int)p->ai_addrlen) == 0) {
            break;                      /* 連線成功 */
        }
        closesocket(s);
        s = INVALID_SOCKET;
    }

    freeaddrinfo(res);

    if (s == INVALID_SOCKET) {
        return 0;
    }
    return (intptr_t)s;
}

int waka_net_recv(intptr_t handle, char *buf, int max_bytes)
{
    int n;

    if (!waka_net_valid(handle) || buf == NULL || max_bytes <= 0) {
        return 0;
    }
    if (max_bytes > (1 << 20)) {
        max_bytes = (1 << 20);
    }

    n = recv((SOCKET)handle, buf, max_bytes, 0);
    if (n <= 0) {
        return 0;                       /* 0 = 對端關閉；錯誤亦回 0 */
    }
    return n;
}

int waka_net_send(intptr_t handle, const char *buf, int len)
{
    int total = 0;

    if (!waka_net_valid(handle) || buf == NULL || len < 0) {
        return -1;
    }
    if (len == 0) {
        return 0;
    }

    while (total < len) {
        int n = send((SOCKET)handle, buf + total, len - total, 0);
        if (n <= 0) {
            return -1;
        }
        total += n;
    }
    return total;
}

void waka_net_close(intptr_t handle)
{
    if (!waka_net_valid(handle)) {
        return;                         /* 0 忽略 */
    }
    (void)closesocket((SOCKET)handle);
}


/* ==========================================================================
 * 內嵌模組 B：和華浏览器原生 UI 引擎（原 ui_engine.c）
 * ======================================================================== */
/* ==========================================================================
 * 和華浏览器 — 原生 Win32 + GDI 自繪引擎（無 HTML/CSS/WebView/JS）
 * 由 lead 針對本專案實作；符號以 ui_ 為前綴，可合併進單檔 和華.c。
 * ======================================================================== */
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <windowsx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <math.h>

#ifndef UI_CHROME_H
#define UI_CHROME_H 64
#endif

/* ---- 色彩（暖紙、墨、朱紅、青綠） ---- */
#define C_PAPER       RGB(244, 239, 229)
#define C_CARD        RGB(255, 253, 248)
#define C_INK         RGB(30, 37, 44)
#define C_INK_SOFT    RGB(74, 82, 86)
#define C_MUTED       RGB(108, 112, 108)
#define C_BORDER      RGB(226, 218, 204)
#define C_ACCENT      RGB(198, 67, 46)
#define C_ACCENT_DARK RGB(160, 49, 33)
#define C_ACCENT_DEEP RGB(134, 38, 26)
#define C_TEAL        RGB(46, 111, 106)
#define C_AMBER       RGB(190, 132, 40)
#define C_CHROME      RGB(24, 33, 43)
#define C_CHROME_SOFT RGB(150, 158, 166)
#define C_TRACK       RGB(232, 226, 214)
#define C_WHITE       RGB(255, 255, 255)
#define C_SHADOW      RGB(228, 220, 205)

typedef enum {
    F_H1 = 0, F_H2, F_PARA, F_TEXT, F_BUTTON, F_INPUT, F_CHECK, F_PROGRESS,
    F_CHROME_BRAND, F_CHROME_TITLE, F_CHROME_SMALL, F_SEAL, F_ADDRESS, F_FONT_COUNT
} UiFontId;

typedef struct UiBox {
    UiNode *node;
    RECT r;
    wchar_t *text;         /* evaluated text (wide, owned) */
    wchar_t **lines;       /* wrapped lines (wide, owned) */
    int nlines;
    int line_h;
    int font;
    int placeholder;
    double num;
} UiBox;

typedef struct UiInputState { UiNode *node; wchar_t text[1024]; int caret; } UiInputState;
typedef struct UiCheckState { UiNode *node; int checked; } UiCheckState;

typedef struct UiEngine {
    UiPage *page;
    UiCallbacks cb;
    HWND hwnd;
    HDC measure_dc;
    HFONT fonts[F_FONT_COUNT];
    UiBox *boxes;
    int nboxes, cap;
    int content_h;
    int scroll_y;
    int hover_kind;        /* 0 none, 1 button/check, 2 input */
    UiNode *hover_node;
    UiNode *focus_node;
    UiInputState *inputs;
    int ninputs, cap_inputs;
    UiCheckState *checks;
    int nchecks, cap_checks;
    wchar_t title[512];
    wchar_t path[1024];
    wchar_t error_text[600];
    DWORD error_until;
    HDC memdc;
    HBITMAP dib;
    void *bits;
    int buf_w, buf_h;
    HGDIOBJ old_bmp;
    int scale;
} UiEngine;

/* ---- 小工具 ---- */
static void *ui_alloc(size_t n) { void *p = calloc(1, n ? n : 1); if (!p) { fputs("和華: out of memory\n", stderr); exit(70); } return p; }
static wchar_t *ui_wcsdup(const wchar_t *s) {
    if (!s) s = L"";
    size_t n = wcslen(s) + 1;
    wchar_t *p = (wchar_t *)ui_alloc(n * sizeof(wchar_t));
    memcpy(p, s, n * sizeof(wchar_t));
    return p;
}
static wchar_t *ui_u8_to_w(const char *s) {
    if (!s) return ui_wcsdup(L"");
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) return ui_wcsdup(L"");
    wchar_t *w = (wchar_t *)ui_alloc((size_t)n * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}
static char *ui_w_to_u8(const wchar_t *w) {
    if (!w) return _strdup("");
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return _strdup("");
    char *s = (char *)ui_alloc((size_t)n);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}
static int ui_clamp_int(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }
static double ui_clamp_double(double v, double a, double b) { return v < a ? a : (v > b ? b : v); }

static UiEngine *ui_engine(UiPage *page) { return page ? (UiEngine *)page->priv : NULL; }

/* ---- 字型 ---- */
static HFONT ui_make_font(int px, int weight) {
    LOGFONTW lf;
    memset(&lf, 0, sizeof lf);
    lf.lfHeight = -px;
    lf.lfWeight = weight;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
    wcscpy(lf.lfFaceName, L"Microsoft YaHei UI");
    HFONT f = CreateFontIndirectW(&lf);
    if (!f) {
        wcscpy(lf.lfFaceName, L"Yu Gothic UI");
        f = CreateFontIndirectW(&lf);
    }
    if (!f) f = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    return f;
}
static void ui_init_fonts(UiEngine *e) {
    e->measure_dc = CreateCompatibleDC(NULL);
    e->fonts[F_H1] = ui_make_font(36, FW_BOLD);
    e->fonts[F_H2] = ui_make_font(26, FW_BOLD);
    e->fonts[F_PARA] = ui_make_font(18, FW_NORMAL);
    e->fonts[F_TEXT] = ui_make_font(17, FW_NORMAL);
    e->fonts[F_BUTTON] = ui_make_font(18, FW_BOLD);
    e->fonts[F_INPUT] = ui_make_font(18, FW_NORMAL);
    e->fonts[F_CHECK] = ui_make_font(17, FW_NORMAL);
    e->fonts[F_PROGRESS] = ui_make_font(14, FW_NORMAL);
    e->fonts[F_CHROME_BRAND] = ui_make_font(22, FW_BOLD);
    e->fonts[F_CHROME_TITLE] = ui_make_font(20, FW_BOLD);
    e->fonts[F_CHROME_SMALL] = ui_make_font(12, FW_NORMAL);
    e->fonts[F_SEAL] = ui_make_font(17, FW_BOLD);
    e->fonts[F_ADDRESS] = ui_make_font(14, FW_NORMAL);
}
static int ui_font_px(int id) {
    switch (id) {
        case F_H1: return 46;
        case F_H2: return 34;
        case F_PARA: return 27;
        case F_TEXT: return 24;
        default: return 22;
    }
}

/* ---- 版面資料 ---- */
static int ui_box_push(UiEngine *e, UiNode *n) {
    if (e->nboxes == e->cap) {
        e->cap = e->cap ? e->cap * 2 : 64;
        e->boxes = (UiBox *)realloc(e->boxes, (size_t)e->cap * sizeof(UiBox));
        if (!e->boxes) { fputs("和華: out of memory\n", stderr); exit(70); }
    }
    UiBox *b = &e->boxes[e->nboxes];
    memset(b, 0, sizeof *b);
    b->node = n;
    return e->nboxes++;
}
static void ui_free_boxes(UiEngine *e) {
    for (int i = 0; i < e->nboxes; i++) {
        UiBox *b = &e->boxes[i];
        free(b->text);
        if (b->lines) {
            for (int k = 0; k < b->nlines; k++) free(b->lines[k]);
            free(b->lines);
        }
    }
    e->nboxes = 0;
}
static UiInputState *ui_input_state(UiEngine *e, UiNode *n, int create) {
    for (int i = 0; i < e->ninputs; i++) if (e->inputs[i].node == n) return &e->inputs[i];
    if (!create) return NULL;
    if (e->ninputs == e->cap_inputs) {
        e->cap_inputs = e->cap_inputs ? e->cap_inputs * 2 : 8;
        e->inputs = (UiInputState *)realloc(e->inputs, (size_t)e->cap_inputs * sizeof(UiInputState));
    }
    UiInputState *s = &e->inputs[e->ninputs++];
    memset(s, 0, sizeof *s); s->node = n;
    return s;
}
static UiCheckState *ui_check_state(UiEngine *e, UiNode *n, int create) {
    for (int i = 0; i < e->nchecks; i++) if (e->checks[i].node == n) return &e->checks[i];
    if (!create) return NULL;
    if (e->nchecks == e->cap_checks) {
        e->cap_checks = e->cap_checks ? e->cap_checks * 2 : 8;
        e->checks = (UiCheckState *)realloc(e->checks, (size_t)e->cap_checks * sizeof(UiCheckState));
    }
    UiCheckState *s = &e->checks[e->nchecks++];
    memset(s, 0, sizeof *s); s->node = n;
    return s;
}

static wchar_t *ui_eval_text(UiEngine *e, void *expr) {
    if (!expr || !e->cb.eval_text) return ui_wcsdup(L"");
    char *s = e->cb.eval_text(e->cb.ctx, expr);
    if (!s) return ui_wcsdup(L"");
    wchar_t *w = ui_u8_to_w(s);
    free(s);
    return w;
}

/* 貪心逐字換行，支援中日文與 Latin；保留 \n 分段 */
static void ui_wrap_text(UiEngine *e, UiBox *b, HFONT font, int line_h, int maxw) {
    const wchar_t *s = b->text ? b->text : L"";
    int cap = 0;
    b->lines = NULL; b->nlines = 0; b->line_h = line_h;
    size_t len = wcslen(s);
    wchar_t *cur = (wchar_t *)ui_alloc((len + 2) * sizeof(wchar_t));
    int clen = 0;
    HGDIOBJ old = SelectObject(e->measure_dc, font);
    for (size_t i = 0; i <= len; i++) {
        wchar_t ch = s[i];
        if (ch == L'\r') continue;
        if (ch == L'\n' || ch == 0) {
            if (b->nlines == cap) { cap = cap ? cap * 2 : 8; b->lines = (wchar_t **)realloc(b->lines, (size_t)cap * sizeof(wchar_t *)); }
            cur[clen] = 0;
            b->lines[b->nlines++] = ui_wcsdup(cur);
            clen = 0;
            if (ch == 0) break;
            continue;
        }
        cur[clen++] = ch; cur[clen] = 0;
        SIZE sz;
        GetTextExtentPoint32W(e->measure_dc, cur, clen, &sz);
        if (sz.cx > maxw && clen > 1) {
            clen--; cur[clen] = 0;
            if (b->nlines == cap) { cap = cap ? cap * 2 : 8; b->lines = (wchar_t **)realloc(b->lines, (size_t)cap * sizeof(wchar_t *)); }
            b->lines[b->nlines++] = ui_wcsdup(cur);
            clen = 0;
            if (ch != L' ') { cur[clen++] = ch; cur[clen] = 0; }
        }
    }
    SelectObject(e->measure_dc, old);
    free(cur);
    if (b->nlines == 0) {
        b->lines = (wchar_t **)ui_alloc(sizeof(wchar_t *));
        b->lines[0] = ui_wcsdup(L"");
        b->nlines = 1;
    }
}
static int ui_text_width(UiEngine *e, HFONT font, const wchar_t *s) {
    HGDIOBJ old = SelectObject(e->measure_dc, font);
    SIZE sz; GetTextExtentPoint32W(e->measure_dc, s, (int)wcslen(s), &sz);
    SelectObject(e->measure_dc, old);
    return sz.cx;
}

/* 版面：回傳高度；boxes 以 DFS 順序附加 */
static int ui_layout_node(UiEngine *e, UiNode *n, int x, int y, int w);
static void ui_layout_children(UiEngine *e, UiNode *n, int x, int y, int w, int gap, int *height_out) {
    int cy = y;
    for (int i = 0; i < n->child_count; i++) {
        int ch = ui_layout_node(e, n->children[i], x, cy, w);
        cy += ch + (i + 1 < n->child_count ? gap : 0);
    }
    *height_out = cy - y;
}
static int ui_layout_node(UiEngine *e, UiNode *n, int x, int y, int w) {
    if (w < 20) w = 20;
    int bi = ui_box_push(e, n);
    int h = 0;
    switch (n->kind) {
        case UI_COND: {
            int show = 0;
            if (n->expr) {
                wchar_t *s = ui_eval_text(e, n->expr);
                if (s) {
                    show = (wcscmp(s, L"真") == 0 || wcscmp(s, L"1") == 0 || wcscmp(s, L"true") == 0);
                    free(s);
                }
            }
            if (show) {
                int ch = 0;
                ui_layout_children(e, n, x, y, w, 14, &ch);
                h = ch;
            }
            break;
        }
        case UI_VBOX:
        case UI_CARD: {
            int pad_l = 0, pad_r = 0, pad_t = 0, pad_b = 0, gap = 14;
            if (n == e->page->root) { pad_l = 40; pad_r = 40; pad_t = 30; pad_b = 38; gap = 16; }
            else if (n->kind == UI_CARD) { pad_l = 24; pad_r = 24; pad_t = 22; pad_b = 24; gap = 12; }
            int cw = w - pad_l - pad_r; if (cw < 20) cw = 20;
            int ch = 0;
            ui_layout_children(e, n, x + pad_l, y + pad_t, cw, gap, &ch);
            h = pad_t + ch + pad_b;
            break;
        }
        case UI_HBOX: {
            int gap = 14;
            int count = n->child_count;
            if (count <= 0) { h = 0; break; }
            int share = (w - gap * (count - 1)) / count;
            if (share < 40) share = 40;
            int cx = x, maxh = 0;
            for (int i = 0; i < count; i++) {
                UiNode *c = n->children[i];
                int cw = share;
                if (c->kind == UI_BUTTON || c->kind == UI_INPUT || c->kind == UI_CHECKBOX) {
                    if (cw > 300) cw = 300;
                }
                int ch = ui_layout_node(e, c, cx, y, cw);
                if (ch > maxh) maxh = ch;
                cx += cw + gap;
            }
            h = maxh;
            break;
        }
        case UI_HEADING:
        case UI_SUBHEADING:
        case UI_PARAGRAPH:
        case UI_TEXT: {
            wchar_t *s = ui_eval_text(e, n->expr);
            e->boxes[bi].text = s;
            int font = n->kind == UI_HEADING ? F_H1 : (n->kind == UI_SUBHEADING ? F_H2 : (n->kind == UI_PARAGRAPH ? F_PARA : F_TEXT));
            int lh = n->kind == UI_HEADING ? 50 : (n->kind == UI_SUBHEADING ? 38 : (n->kind == UI_PARAGRAPH ? 30 : 27));
            e->boxes[bi].font = font;
            ui_wrap_text(e, &e->boxes[bi], e->fonts[font], lh, w);
            h = e->boxes[bi].nlines * lh;
            break;
        }
        case UI_BUTTON: {
            e->boxes[bi].text = ui_eval_text(e, n->expr);
            e->boxes[bi].font = F_BUTTON;
            h = 50;
            break;
        }
        case UI_INPUT: {
            wchar_t *ph = ui_eval_text(e, n->expr);
            UiInputState *st = ui_input_state(e, n, 1);
            if (st && st->text[0]) {
                e->boxes[bi].text = ui_wcsdup(st->text);
                e->boxes[bi].placeholder = 0;
            } else {
                e->boxes[bi].text = ph;
                e->boxes[bi].placeholder = 1;
            }
            if (st && st->text[0]) free(ph);
            e->boxes[bi].font = F_INPUT;
            h = 48;
            break;
        }
        case UI_CHECKBOX: {
            e->boxes[bi].text = ui_eval_text(e, n->expr);
            e->boxes[bi].font = F_CHECK;
            h = 36;
            break;
        }
        case UI_PROGRESS: {
            wchar_t *s = ui_eval_text(e, n->expr);
            e->boxes[bi].num = ui_clamp_double(wcstod(s, NULL), 0, 100);
            free(s);
            e->boxes[bi].font = F_PROGRESS;
            h = 28;
            break;
        }
        case UI_SPACER: {
            double v = 12.0;
            if (n->expr) {
                wchar_t *s = ui_eval_text(e, n->expr);
                v = wcstod(s, NULL);
                free(s);
            }
            if (v < 0) v = 0;
            if (v > 120) v = 120;
            h = (int)v;
            break;
        }
        case UI_DIVIDER:
            h = 8;
            break;
    }
    e->boxes[bi].r.left = x; e->boxes[bi].r.top = y;
    e->boxes[bi].r.right = x + w; e->boxes[bi].r.bottom = y + h;
    return h;
}
static int ui_layout(UiEngine *e, int width) {
    ui_free_boxes(e);
    int h = ui_layout_node(e, e->page->root, 0, 0, width);
    e->content_h = h;
    return h;
}

/* ---- 繪圖原語（GDI） ---- */
static void ui_round(HDC dc, int x, int y, int w, int h, int r, COLORREF fill, COLORREF border) {
    if (w <= 0 || h <= 0) return;
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    RoundRect(dc, x, y, x + w, y + h, r * 2, r * 2);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(br); DeleteObject(pen);
}
static void ui_rect(HDC dc, int x, int y, int w, int h, COLORREF c) {
    RECT r; r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    HBRUSH br = CreateSolidBrush(c); FillRect(dc, &r, br); DeleteObject(br);
}
static void ui_text_line(HDC dc, HFONT font, COLORREF color, int x, int y, const wchar_t *s) {
    if (!s || !*s) return;
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color); SetBkMode(dc, TRANSPARENT);
    TextOutW(dc, x, y, s, (int)wcslen(s));
    SelectObject(dc, old);
}

/* ---- DIB / 點陣圖 ---- */
static void ui_release_dib(UiEngine *e) {
    if (e->memdc) {
        if (e->old_bmp) SelectObject(e->memdc, e->old_bmp);
        DeleteDC(e->memdc); e->memdc = NULL; e->old_bmp = NULL;
    }
    if (e->dib) { DeleteObject(e->dib); e->dib = NULL; }
    e->bits = NULL; e->buf_w = e->buf_h = 0;
}
static int ui_ensure_dib(UiEngine *e, int w, int h) {
    if (e->dib && e->buf_w == w && e->buf_h == h) return 0;
    ui_release_dib(e);
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof bmi);
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; /* top-down */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HDC screen = GetDC(NULL);
    HBITMAP dib = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, screen);
    if (!dib || !bits) return -1;
    e->dib = dib; e->bits = bits; e->buf_w = w; e->buf_h = h;
    e->memdc = CreateCompatibleDC(NULL);
    e->old_bmp = SelectObject(e->memdc, dib);
    return 0;
}

/* ---- 繪製一頁 ---- */
static void ui_draw_chrome(UiEngine *e, HDC dc, int w) {
    /* 頂欄只保留兩項功能性內容：目前頁面的網址、重新載入按鈕。
       不顯示浏览器名稱、介紹、印章、頁面標題或任何裝飾性文字。 */
    ui_rect(dc, 0, 0, w, UI_CHROME_H, C_CHROME);
    ui_rect(dc, 0, UI_CHROME_H - 3, w, 3, C_ACCENT);
    int reload_w = 108, reload_h = 36, reload_x = w - 24 - reload_w, reload_y = 14;
    int ax = 24, ay = 14, ah = 36;
    int aw = reload_x - 12 - ax;
    if (aw < 120) aw = 120;
    /* 網址欄 */
    ui_round(dc, ax, ay, aw, ah, 9, RGB(14, 23, 32), RGB(58, 73, 88));
    {
        RECT r; r.left = ax + 14; r.top = ay; r.right = ax + aw - 14; r.bottom = ay + ah;
        HGDIOBJ old = SelectObject(dc, e->fonts[F_ADDRESS]);
        SetTextColor(dc, RGB(221, 228, 234)); SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, e->path[0] ? e->path : L"about:blank", -1, &r,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, old);
    }
    /* 重新載入（F5） */
    ui_round(dc, reload_x, reload_y, reload_w, reload_h, 9, RGB(40, 52, 64), RGB(70, 83, 96));
    {
        RECT r; r.left = reload_x; r.top = reload_y; r.right = reload_x + reload_w; r.bottom = reload_y + reload_h;
        HGDIOBJ old = SelectObject(dc, e->fonts[F_CHROME_SMALL]);
        SetTextColor(dc, C_WHITE); SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, L"↻ 重新载入", -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, old);
    }
}

static void ui_draw_toast(UiEngine *e, HDC dc, int w, int h) {
    if (!e->error_text[0] || GetTickCount() > e->error_until) return;
    int tw = w - 100; if (tw > 860) tw = 860; if (tw < 240) tw = 240;
    int x = (w - tw) / 2, y = h - 66;
    ui_round(dc, x, y, tw, 44, 10, C_ACCENT_DEEP, C_ACCENT_DEEP);
    RECT r; r.left = x + 18; r.top = y; r.right = x + tw - 18; r.bottom = y + 44;
    HGDIOBJ old = SelectObject(dc, e->fonts[F_TEXT]);
    SetTextColor(dc, C_WHITE); SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, e->error_text, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, old);
}

static void ui_draw_page(UiEngine *e, HDC dc, int w, int h, int chrome, int scroll) {
    RECT full; full.left = 0; full.top = 0; full.right = w; full.bottom = h;
    HBRUSH bg = CreateSolidBrush(C_PAPER); FillRect(dc, &full, bg); DeleteObject(bg);
    int save = SaveDC(dc);
    IntersectClipRect(dc, 0, chrome, w, h);
    HGDIOBJ old_font = NULL;
    for (int i = 0; i < e->nboxes; i++) {
        UiBox *b = &e->boxes[i];
        UiNode *n = b->node;
        int x = b->r.left, y = b->r.top - scroll + chrome;
        int bw = b->r.right - b->r.left, bh = b->r.bottom - b->r.top;
        switch (n->kind) {
            case UI_CARD: {
                ui_round(dc, x, y + 3, bw, bh, 16, C_SHADOW, C_SHADOW);
                ui_round(dc, x, y, bw, bh, 16, C_CARD, C_BORDER);
                break;
            }
            case UI_HEADING:
            case UI_SUBHEADING:
            case UI_PARAGRAPH:
            case UI_TEXT: {
                COLORREF col = n->kind == UI_PARAGRAPH || n->kind == UI_TEXT ? C_INK_SOFT : C_INK;
                HGDIOBJ of = SelectObject(dc, e->fonts[b->font]);
                SetTextColor(dc, col); SetBkMode(dc, TRANSPARENT);
                for (int k = 0; k < b->nlines; k++) {
                    TextOutW(dc, x, y + k * b->line_h, b->lines[k], (int)wcslen(b->lines[k]));
                }
                SelectObject(dc, of);
                break;
            }
            case UI_BUTTON: {
                int hov = (e->hover_node == n);
                COLORREF fill = hov ? C_ACCENT_DARK : C_ACCENT;
                ui_round(dc, x, y + 2, bw, bh, 10, C_SHADOW, C_SHADOW);
                ui_round(dc, x, y, bw, bh, 10, fill, fill);
                RECT r; r.left = x + 12; r.top = y; r.right = x + bw - 12; r.bottom = y + bh;
                HGDIOBJ of = SelectObject(dc, e->fonts[F_BUTTON]);
                SetTextColor(dc, C_WHITE); SetBkMode(dc, TRANSPARENT);
                DrawTextW(dc, b->text ? b->text : L"", -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                SelectObject(dc, of);
                break;
            }
            case UI_INPUT: {
                int focus = (e->focus_node == n);
                int hov = (e->hover_node == n);
                COLORREF border = focus ? C_ACCENT : (hov ? RGB(190, 178, 160) : C_BORDER);
                ui_round(dc, x, y, bw, bh, 8, C_WHITE, border);
                RECT r; r.left = x + 14; r.top = y; r.right = x + bw - 14; r.bottom = y + bh;
                HGDIOBJ of = SelectObject(dc, e->fonts[F_INPUT]);
                SetTextColor(dc, b->placeholder ? C_MUTED : C_INK); SetBkMode(dc, TRANSPARENT);
                DrawTextW(dc, b->text ? b->text : L"", -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                if (focus) {
                    UiInputState *st = ui_input_state(e, n, 0);
                    int caret = st ? st->caret : 0;
                    int textlen = st ? (int)wcslen(st->text) : 0;
                    if (caret > textlen) caret = textlen;
                    int prefix = b->placeholder ? 0 : caret;
                    SIZE sz; sz.cx = 0; sz.cy = 0;
                    if (!b->placeholder && b->text) GetTextExtentPoint32W(dc, b->text, prefix, &sz);
                    int cx = x + 14 + sz.cx;
                    if (cx > x + bw - 12) cx = x + bw - 12;
                    ui_rect(dc, cx + 1, y + 11, 2, bh - 22, C_INK);
                }
                SelectObject(dc, of);
                break;
            }
            case UI_CHECKBOX: {
                int checked = 0;
                UiCheckState *cs = ui_check_state(e, n, 0);
                if (cs) checked = cs->checked;
                int hov = (e->hover_node == n);
                int bx = x, by = y + (bh - 20) / 2;
                ui_round(dc, bx, by, 20, 20, 5, checked ? C_ACCENT : C_WHITE,
                         checked ? C_ACCENT : (hov ? RGB(190, 178, 160) : C_BORDER));
                if (checked) {
                    HPEN pen = CreatePen(PS_SOLID, 2, C_WHITE);
                    HGDIOBJ op = SelectObject(dc, pen);
                    MoveToEx(dc, bx + 4, by + 10, NULL);
                    LineTo(dc, bx + 8, by + 14);
                    LineTo(dc, bx + 16, by + 5);
                    SelectObject(dc, op); DeleteObject(pen);
                }
                RECT r; r.left = x + 30; r.top = y; r.right = x + bw; r.bottom = y + bh;
                HGDIOBJ of = SelectObject(dc, e->fonts[F_CHECK]);
                SetTextColor(dc, C_INK); SetBkMode(dc, TRANSPARENT);
                DrawTextW(dc, b->text ? b->text : L"", -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                SelectObject(dc, of);
                break;
            }
            case UI_PROGRESS: {
                int barw = bw - 48; if (barw < 12) barw = 12;
                int ty = y + 6, th = 14;
                ui_round(dc, x, ty, barw, th, 7, C_TRACK, C_TRACK);
                double pct = b->num; if (pct < 0) pct = 0; if (pct > 100) pct = 100;
                int fw = (int)(barw * pct / 100.0 + 0.5);
                if (fw > 0) {
                    if (fw < th) fw = th;
                    if (fw > barw) fw = barw;
                    COLORREF fc = pct >= 75 ? C_TEAL : (pct >= 50 ? C_AMBER : C_ACCENT);
                    ui_round(dc, x, ty, fw, th, 7, fc, fc);
                }
                wchar_t pctw[32];
                swprintf(pctw, 32, L"%d%%", (int)(pct + 0.5));
                RECT pr; pr.left = x + barw + 6; pr.top = y; pr.right = x + bw; pr.bottom = y + bh;
                HGDIOBJ of = SelectObject(dc, e->fonts[F_PROGRESS]);
                SetTextColor(dc, C_INK_SOFT); SetBkMode(dc, TRANSPARENT);
                DrawTextW(dc, pctw, -1, &pr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                SelectObject(dc, of);
                break;
            }
            case UI_DIVIDER: {
                ui_rect(dc, x, y + 3, bw, 1, C_BORDER);
                break;
            }
            default: break;
        }
    }
    (void)old_font;
    RestoreDC(dc, save);
    ui_draw_chrome(e, dc, w);
    /* 捲動條 */
    if (e->content_h > h - chrome) {
        int track_x = w - 10, track_y = chrome + 15, track_h = h - chrome - 30;
        if (track_h < 20) track_h = 20;
        ui_rect(dc, track_x, track_y, 5, track_h, RGB(233, 226, 213));
        int max_scroll = e->content_h - (h - chrome);
        int thumb_h = (int)((double)track_h * (h - chrome) / (double)e->content_h);
        if (thumb_h < 30) thumb_h = 30;
        if (thumb_h > track_h) thumb_h = track_h;
        int thumb_y = track_y + (max_scroll > 0 ? (int)((double)(track_h - thumb_h) * scroll / max_scroll) : 0);
        ui_rect(dc, track_x, thumb_y, 5, thumb_h, RGB(191, 180, 162));
    }
    ui_draw_toast(e, dc, w, h);
}

/* ---- 命中測試 ---- */
static UiNode *ui_hit(UiEngine *e, int px, int py) {
    if (py < UI_CHROME_H) return NULL;
    int yc = py - UI_CHROME_H + e->scroll_y;
    for (int i = e->nboxes - 1; i >= 0; i--) {
        UiBox *b = &e->boxes[i];
        if (b->node->kind != UI_BUTTON && b->node->kind != UI_INPUT && b->node->kind != UI_CHECKBOX) continue;
        if (px >= b->r.left && px < b->r.right && yc >= b->r.top && yc < b->r.bottom) return b->node;
    }
    return NULL;
}
static int ui_hit_kind(UiEngine *e, int px, int py) {
    UiNode *n = ui_hit(e, px, py);
    if (!n) return 0;
    return n->kind == UI_INPUT ? 2 : 1;
}

static void ui_clamp_scroll(UiEngine *e, int view_h) {
    int maxs = e->content_h - view_h;
    if (maxs < 0) maxs = 0;
    if (e->scroll_y > maxs) e->scroll_y = maxs;
    if (e->scroll_y < 0) e->scroll_y = 0;
}

static UiBox *ui_box_for(UiEngine *e, UiNode *n) {
    for (int i = 0; i < e->nboxes; i++) if (e->boxes[i].node == n) return &e->boxes[i];
    return NULL;
}

static void ui_input_changed(UiEngine *e) {
    if (!e->focus_node || e->focus_node->kind != UI_INPUT) return;
    if (e->focus_node->handler && e->cb.run_handler) {
        UiInputState *st = ui_input_state(e, e->focus_node, 1);
        if (!st) return;
        char *u = ui_w_to_u8(st->text);
        e->cb.run_handler(e->cb.ctx, e->focus_node->handler, u);
        free(u);
    }
}

static void ui_input_clamp(UiInputState *st) {
    int n = (int)wcslen(st->text);
    if (st->caret < 0) st->caret = 0;
    if (st->caret > n) st->caret = n;
}

static void ui_input_insert(UiEngine *e, UiInputState *st, const wchar_t *s, int count) {
    (void)e;
    if (!s || count <= 0) return;
    int n = (int)wcslen(st->text);
    if (st->caret < 0) st->caret = 0;
    if (st->caret > n) st->caret = n;
    int room = 1023 - n;
    if (count > room) count = room;
    if (count <= 0) return;
    memmove(st->text + st->caret + count, st->text + st->caret, (size_t)(n - st->caret + 1) * sizeof(wchar_t));
    for (int i = 0; i < count; i++) {
        wchar_t ch = s[i];
        if (ch == L'\r' || ch == L'\n' || ch == L'\t') ch = L' ';
        st->text[st->caret + i] = ch;
    }
    st->caret += count;
}

static int ui_clipboard_paste(UiEngine *e, UiInputState *st) {
    if (!e->hwnd || !OpenClipboard(e->hwnd)) return 0;
    int changed = 0;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const wchar_t *s = (const wchar_t *)GlobalLock(h);
        if (s) {
            wchar_t buf[2048];
            int k = 0;
            for (const wchar_t *p = s; *p && k < 2047; p++) {
                wchar_t ch = *p;
                if (ch == L'\r' || ch == L'\n' || ch == L'\t') ch = L' ';
                if (ch >= 32 || ch == L' ') buf[k++] = ch;
            }
            buf[k] = 0;
            if (k > 0) { ui_input_insert(e, st, buf, k); changed = 1; }
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return changed;
}

static void ui_input_caret_from_x(UiEngine *e, UiNode *n, int px) {
    UiInputState *st = ui_input_state(e, n, 1);
    if (!st) return;
    int len = (int)wcslen(st->text);
    if (len == 0) { st->caret = 0; return; }
    UiBox *b = ui_box_for(e, n);
    int left = (b ? b->r.left : 0) + 14;
    HGDIOBJ old = SelectObject(e->measure_dc, e->fonts[F_INPUT]);
    int best = 0, bestd = INT_MAX;
    for (int i = 0; i <= len; i++) {
        SIZE sz; GetTextExtentPoint32W(e->measure_dc, st->text, i, &sz);
        int d = abs((left + sz.cx) - px);
        if (d < bestd) { bestd = d; best = i; }
    }
    SelectObject(e->measure_dc, old);
    st->caret = best;
}

static void ui_edit_input(UiEngine *e, WPARAM ch) {
    if (!e->focus_node || e->focus_node->kind != UI_INPUT) return;
    UiInputState *st = ui_input_state(e, e->focus_node, 1);
    if (!st) return;
    ui_input_clamp(st);
    int changed = 0;
    if (ch == 8) {
        if (st->caret > 0) {
            int n = (int)wcslen(st->text);
            memmove(st->text + st->caret - 1, st->text + st->caret, (size_t)(n - st->caret + 1) * sizeof(wchar_t));
            st->caret--;
            changed = 1;
        }
    } else if (ch >= 32 && ch != 127) {
        wchar_t c = (wchar_t)ch;
        ui_input_insert(e, st, &c, 1);
        changed = 1;
    }
    if (changed) ui_input_changed(e);
}

static int ui_reload_hit(int w, int x, int y) {
    return x >= w - 134 && x <= w - 22 && y >= 10 && y <= 54;
}

/* 重新載入：以相同命令列啟動新程序，舊視窗關閉（F5／重新载入按鈕）。 */
static int ui_relaunch_page(void) {
    wchar_t *cmd = GetCommandLineW();
    if (!cmd) return 0;
    size_t n = wcslen(cmd);
    wchar_t *copy = (wchar_t *)ui_alloc((n + 1) * sizeof(wchar_t));
    wcscpy(copy, cmd);
    STARTUPINFOW si; PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si); memset(&pi, 0, sizeof pi);
    si.cb = sizeof si;
    BOOL ok = CreateProcessW(NULL, copy, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
    if (ok) { CloseHandle(pi.hProcess); CloseHandle(pi.hThread); }
    free(copy);
    return ok ? 1 : 0;
}

static void ui_click(UiEngine *e, int px, int py) {
    UiNode *n = ui_hit(e, px, py);
    e->focus_node = NULL;
    if (!n) return;
    if (n->kind == UI_INPUT) {
        e->focus_node = n;
        ui_input_caret_from_x(e, n, px);
        return;
    }
    if (n->kind == UI_CHECKBOX) {
        UiCheckState *cs = ui_check_state(e, n, 1);
        if (cs) {
            cs->checked = !cs->checked;
            if (n->handler && e->cb.run_handler) {
                char *u = ui_w_to_u8(cs->checked ? L"真" : L"偽");
                e->cb.run_handler(e->cb.ctx, n->handler, u);
                free(u);
            }
        }
        return;
    }
    if (n->kind == UI_BUTTON && n->handler && e->cb.run_handler) {
        e->cb.run_handler(e->cb.ctx, n->handler, NULL);
    }
}

/* ---- 視窗 ---- */
static LRESULT CALLBACK ui_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    UiEngine *e = (UiEngine *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return TRUE;
        }
        case WM_CREATE:
            if (e) e->hwnd = hwnd;
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            if (e) InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (e && e->page) {
                RECT rc; GetClientRect(hwnd, &rc);
                int w = rc.right - rc.left, h = rc.bottom - rc.top;
                if (w > 0 && h > 0) {
                    ui_layout(e, w);
                    e->scroll_y = ui_clamp_int(e->scroll_y, 0, e->content_h > h - UI_CHROME_H ? e->content_h - (h - UI_CHROME_H) : 0);
                    if (ui_ensure_dib(e, w, h) == 0) {
                        ui_draw_page(e, e->memdc, w, h, UI_CHROME_H, e->scroll_y);
                        BitBlt(hdc, 0, 0, w, h, e->memdc, 0, 0, SRCCOPY);
                    }
                }
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!e) return 0;
            int x = (int)(short)LOWORD(lp), y = (int)(short)HIWORD(lp);
            UiNode *n = ui_hit(e, x, y);
            if (n != e->hover_node) {
                e->hover_node = n;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            TRACKMOUSEEVENT tme; memset(&tme, 0, sizeof tme);
            tme.cbSize = sizeof tme; tme.dwFlags = TME_LEAVE; tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (e) { e->hover_node = NULL; InvalidateRect(hwnd, NULL, FALSE); }
            return 0;
        case WM_SETCURSOR:
            if (e && LOWORD(lp) == HTCLIENT) {
                POINT pt; GetCursorPos(&pt); ScreenToClient(hwnd, &pt);
                int k = ui_hit_kind(e, pt.x, pt.y);
                SetCursor(LoadCursor(NULL, k == 2 ? IDC_IBEAM : (k == 1 ? IDC_HAND : IDC_ARROW)));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN: {
            if (!e) return 0;
            SetFocus(hwnd);
            int x = (int)(short)LOWORD(lp), y = (int)(short)HIWORD(lp);
            RECT crc; GetClientRect(hwnd, &crc);
            if (y < UI_CHROME_H && ui_reload_hit(crc.right, x, y)) {
                if (ui_relaunch_page()) PostQuitMessage(0);
                return 0;
            }
            ui_click(e, x, y);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_KEYDOWN: {
            if (!e) return 0;
            if (wp == VK_F5 || (wp == 'R' && (GetKeyState(VK_CONTROL) & 0x8000))) {
                if (ui_relaunch_page()) PostQuitMessage(0);
                return 0;
            }
            if (!e->focus_node || e->focus_node->kind != UI_INPUT) return 0;
            UiInputState *st = ui_input_state(e, e->focus_node, 1);
            if (!st) return 0;
            ui_input_clamp(st);
            int changed = 0, moved = 0;
            switch (wp) {
                case VK_LEFT: if (st->caret > 0) { st->caret--; moved = 1; } break;
                case VK_RIGHT: { int n = (int)wcslen(st->text); if (st->caret < n) { st->caret++; moved = 1; } break; }
                case VK_HOME: if (st->caret != 0) { st->caret = 0; moved = 1; } break;
                case VK_END: { int n = (int)wcslen(st->text); if (st->caret != n) { st->caret = n; moved = 1; } break; }
                case VK_DELETE: {
                    int n = (int)wcslen(st->text);
                    if (st->caret < n) {
                        memmove(st->text + st->caret, st->text + st->caret + 1, (size_t)(n - st->caret) * sizeof(wchar_t));
                        changed = 1;
                    }
                    break;
                }
                case 'V': /* Ctrl+V */
                    if (GetKeyState(VK_CONTROL) & 0x8000) {
                        if (ui_clipboard_paste(e, st)) changed = 1;
                    }
                    break;
                default: break;
            }
            if (changed) ui_input_changed(e);
            if (changed || moved) InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_CHAR: {
            if (!e) return 0;
            if (e->focus_node && e->focus_node->kind == UI_INPUT) {
                ui_edit_input(e, wp);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (!e) return 0;
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            RECT rc; GetClientRect(hwnd, &rc);
            int view_h = (rc.bottom - rc.top) - UI_CHROME_H;
            e->scroll_y -= (delta / WHEEL_DELTA) * 72;
            int maxs = e->content_h - view_h; if (maxs < 0) maxs = 0;
            e->scroll_y = ui_clamp_int(e->scroll_y, 0, maxs);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_TIMER:
            if (e && e->error_text[0] && GetTickCount() > e->error_until) {
                e->error_text[0] = 0;
                KillTimer(hwnd, 1);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static ATOM ui_register_class(void) {
    static ATOM atom = 0;
    if (atom) return atom;
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = ui_wndproc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = NULL;
    wc.lpszClassName = L"WakaBrowserWindow";
    wc.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    atom = RegisterClassExW(&wc);
    return atom;
}

int ui_page_run(UiPage *page) {
    UiEngine *e = ui_engine(page);
    if (!e) return 1;
    SetProcessDPIAware();
    if (page->width < 640) page->width = 640;
    if (page->height < 480) page->height = 480;
    if (!ui_register_class()) return 1;
    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT wr; wr.left = 0; wr.top = 0; wr.right = page->width; wr.bottom = page->height + UI_CHROME_H;
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    RECT work; SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int sw = work.right - work.left, sh = work.bottom - work.top;
    if (ww > sw) ww = sw;
    if (wh > sh) wh = sh;
    int wx = work.left + (sw - ww) / 2, wy = work.top + (sh - wh) / 2;
    wchar_t title[700];
    wcsncpy(title, e->path[0] ? e->path : L"about:blank", 699);
    title[699] = 0;
    HWND hwnd = CreateWindowExW(0, L"WakaBrowserWindow", title, style, wx, wy, ww, wh,
                                NULL, NULL, GetModuleHandleW(NULL), e);
    if (!hwnd) return 1;
    e->hwnd = hwnd;
    SetWindowTextW(hwnd, title);
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    SetFocus(hwnd);
    /* 若這個 console 只屬於本程序（例如從捷徑啟動），隱藏它，只留瀏覽器視窗。
       從終端機啟動時 console 由多個程序共用，不動它。 */
    {
        DWORD cpl[8];
        if (GetConsoleProcessList(cpl, 8) == 1) {
            HWND con = GetConsoleWindow();
            if (con) ShowWindow(con, SW_HIDE);
        }
    }
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    e->hwnd = NULL;
    return 0;
}

void ui_page_show_error(UiPage *page, const char *message) {
    UiEngine *e = ui_engine(page);
    if (!e) return;
    wchar_t *w = ui_u8_to_w(message && *message ? message : "操作失败");
    wcsncpy(e->error_text, w, 599); e->error_text[599] = 0;
    free(w);
    e->error_until = GetTickCount() + 5000;
    if (e->hwnd) {
        SetTimer(e->hwnd, 1, 300, NULL);
        InvalidateRect(e->hwnd, NULL, FALSE);
    }
}

/* ---- BMP 輸出 ---- */
static int ui_save_bmp(const wchar_t *path, int w, int h, const unsigned int *bits) {
    FILE *f = _wfopen(path, L"wb");
    if (!f) return -1;
    int row = w * 3;
    int pad = (4 - (row % 4)) % 4;
    int size = row + pad;
    BITMAPFILEHEADER bf; memset(&bf, 0, sizeof bf);
    BITMAPINFOHEADER bi; memset(&bi, 0, sizeof bi);
    bf.bfType = 0x4D42;
    bf.bfOffBits = sizeof(bf) + sizeof(bi);
    bf.bfSize = bf.bfOffBits + (DWORD)size * (DWORD)h;
    bi.biSize = sizeof(bi);
    bi.biWidth = w; bi.biHeight = h; bi.biPlanes = 1; bi.biBitCount = 24;
    bi.biCompression = BI_RGB;
    bi.biSizeImage = (DWORD)size * (DWORD)h;
    fwrite(&bf, sizeof bf, 1, f);
    fwrite(&bi, sizeof bi, 1, f);
    unsigned char zero[4] = {0, 0, 0, 0};
    for (int y = h - 1; y >= 0; y--) {
        const unsigned int *p = bits + (size_t)y * (size_t)w;
        for (int x = 0; x < w; x++) {
            unsigned int px = p[x];
            unsigned char bgr[3];
            bgr[0] = (unsigned char)(px & 0xFF);
            bgr[1] = (unsigned char)((px >> 8) & 0xFF);
            bgr[2] = (unsigned char)((px >> 16) & 0xFF);
            fwrite(bgr, 1, 3, f);
        }
        if (pad) fwrite(zero, 1, (size_t)pad, f);
    }
    fclose(f);
    return 0;
}

int ui_page_render_bmp(UiPage *page, const char *bmp_path) {
    UiEngine *e = ui_engine(page);
    if (!e || !e->page) return 1;
    int w = page->width > 0 ? page->width : 1000;
    ui_layout(e, w);
    int content_h = e->content_h;
    int view_h = page->height > 0 ? page->height : 720;
    int total_h = UI_CHROME_H + (content_h > view_h ? content_h : view_h);
    if (ui_ensure_dib(e, w, total_h) != 0) return 1;
    e->scroll_y = 0;
    ui_draw_page(e, e->memdc, w, total_h, UI_CHROME_H, 0);
    GdiFlush();
    wchar_t *wp = ui_u8_to_w(bmp_path);
    int rc = ui_save_bmp(wp, w, total_h, (const unsigned int *)e->bits);
    free(wp);
    return rc == 0 ? 0 : 1;
}

/* ---- 公開 API ---- */
/* 把本地頁面路徑轉成位址列顯示的 file:/// 網址（Windows 絕對路徑、斜線化）。 */
static void ui_make_file_url(const wchar_t *src, wchar_t *out, int cap) {
    wchar_t full[2048];
    const wchar_t *use = src;
    if (src && *src) {
        DWORD n = GetFullPathNameW(src, 2048, full, NULL);
        if (n > 0 && n < 2048) use = full;
    }
    int j = 0;
    const wchar_t *pre = L"file:///";
    while (*pre && j < cap - 1) out[j++] = *pre++;
    if (use) {
        for (const wchar_t *p = use; *p && j < cap - 1; p++) out[j++] = (*p == L'\\') ? L'/' : *p;
    }
    out[j] = 0;
}

UiPage *ui_page_new(const char *title, int width, int height, const char *source_path) {
    UiPage *p = (UiPage *)ui_alloc(sizeof(UiPage));
    p->title = _strdup(title ? title : "");
    p->width = width > 0 ? width : 1000;
    p->height = height > 0 ? height : 720;
    p->source_path = source_path ? _strdup(source_path) : NULL;
    UiEngine *e = (UiEngine *)ui_alloc(sizeof(UiEngine));
    e->page = p;
    e->title[0] = 0; e->path[0] = 0;
    if (title) { wchar_t *w = ui_u8_to_w(title); wcsncpy(e->title, w, 511); e->title[511] = 0; free(w); }
    if (source_path) {
        wchar_t *w = ui_u8_to_w(source_path);
        if (wcsncmp(w, L"about:", 6) == 0 || wcsncmp(w, L"http://", 7) == 0 || wcsncmp(w, L"https://", 8) == 0) {
            wcsncpy(e->path, w, 1023); e->path[1023] = 0;
        } else ui_make_file_url(w, e->path, 1024);
        free(w);
    } else { wcscpy(e->path, L"about:blank"); }
    ui_init_fonts(e);
    p->priv = e;
    p->root = ui_node_new(UI_VBOX, NULL);
    return p;
}
void ui_page_set_callbacks(UiPage *page, UiCallbacks cb) {
    UiEngine *e = ui_engine(page);
    if (e) e->cb = cb;
}
UiNode *ui_node_new(UiKind kind, void *expr) {
    UiNode *n = (UiNode *)ui_alloc(sizeof(UiNode));
    n->kind = kind; n->expr = expr;
    return n;
}
void ui_node_set_handler(UiNode *node, void *handler) { if (node) node->handler = handler; }
void ui_node_append(UiNode *parent, UiNode *child) {
    if (!parent || !child) return;
    if (parent->child_count == parent->child_cap) {
        parent->child_cap = parent->child_cap ? parent->child_cap * 2 : 4;
        parent->children = (UiNode **)realloc(parent->children, (size_t)parent->child_cap * sizeof(UiNode *));
        if (!parent->children) { fputs("和華: out of memory\n", stderr); exit(70); }
    }
    parent->children[parent->child_count++] = child;
    child->parent = parent;
}
void ui_page_append_root(UiPage *page, UiNode *child) { if (page) ui_node_append(page->root, child); }

static void ui_free_node(UiNode *n) {
    if (!n) return;
    for (int i = 0; i < n->child_count; i++) ui_free_node(n->children[i]);
    free(n->children);
    free(n);
}
void ui_page_free(UiPage *page) {
    if (!page) return;
    UiEngine *e = ui_engine(page);
    if (e) {
        ui_free_boxes(e);
        for (int i = 0; i < F_FONT_COUNT; i++) if (e->fonts[i]) DeleteObject(e->fonts[i]);
        if (e->measure_dc) DeleteDC(e->measure_dc);
        ui_release_dib(e);
        free(e->boxes); free(e->inputs); free(e->checks);
        free(e);
    }
    ui_free_node(page->root);
    free(page->title); free(page->source_path);
    free(page);
}


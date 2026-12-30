#ifndef M0_I18N_H
#define M0_I18N_H

/* Zero-overhead compile-time UI localization.
 * Default build: Chinese (TR selects zh).
 * English build: compile with -DM0_LANG_EN=1 (TR selects en). */
#if defined(M0_LANG_EN) && M0_LANG_EN
#define TR(zh, en) (en)
#else
#define TR(zh, en) (zh)
#endif

#endif

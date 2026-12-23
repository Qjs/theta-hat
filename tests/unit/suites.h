#ifndef PE_SUITES_H
#define PE_SUITES_H
/* Each test file runs its own tests from one of these. */
void suite_diag(void);
void suite_lang(void);
void suite_model(void);
void suite_tape(void);
void suite_sym(void);
void suite_csv(void);
void suite_table(void);
void suite_bind(void);
void suite_linalg(void);
void suite_fit(void);
void suite_nist(void);
void suite_stats(void);
void suite_session(void);
void suite_examples(void);
void suite_highlight(void);
void suite_help(void);
void suite_import(void);
void suite_plotdata(void);
void suite_json(void);
void suite_engine(void);
void suite_raster(void);
void suite_image(void);
#endif

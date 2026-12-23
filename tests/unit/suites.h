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
#endif

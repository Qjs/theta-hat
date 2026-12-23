#include "suites.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

int main(void) {
    UNITY_BEGIN();
    suite_diag();
    suite_lang();
    suite_model();
    suite_tape();
    suite_sym();
    suite_csv();
    suite_table();
    suite_bind();
    return UNITY_END();
}

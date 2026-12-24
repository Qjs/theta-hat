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
    suite_linalg();
    suite_fit();
    suite_nist();
    suite_stats();
    suite_bootstrap();
    suite_job();
    suite_columns();
    suite_likelihood();
    suite_session();
    suite_examples();
    suite_highlight();
    suite_math();
    suite_help();
    suite_import();
    suite_project();
    suite_plotdata();
    suite_json();
    suite_engine();
    suite_raster();
    suite_image();
    suite_touch();
    return UNITY_END();
}

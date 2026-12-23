#include "suites.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

int main(void) {
    UNITY_BEGIN();
    suite_diag();
    suite_lang();
    return UNITY_END();
}

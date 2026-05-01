#include "test_util.h"

void test_parser(void);
void test_storage(void);
void test_exec(void);

int main(void) {
    test_parser();
    test_storage();
    test_exec();
    printf("all tests passed\n");
    return 0;
}

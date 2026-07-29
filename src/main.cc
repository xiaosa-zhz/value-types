#include "polymorphic_test.hh"
#include "indirect_test.hh"
#include <print>

static void run_tests() {
    mylib::tests::test_polymorphic_basic();
    mylib::tests::test_polymorphic_incomplete();
    mylib::tests::test_polymorphic_recursive();
    mylib::tests::test_indirect_basic();
    mylib::tests::test_indirect_incomplete();
}

int main() {
    run_tests();
    std::println("All tests passed!");
}

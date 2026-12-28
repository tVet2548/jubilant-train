#!/usr/bin/env bash
set -euo pipefail

work=${1:?provide a writable build directory}
gcc -std=c11 -c app/src/main/cpp/seccomp_policy.c -o "$work/pie-test-policy.o"
gcc -std=c11 tools/tests/test_nested_binder.c "$work/pie-test-policy.o" -o "$work/nested-binder-test"
g++ -std=c++17 -pthread tools/tests/test_pie_graphics.cpp -ldl -o "$work/pie-graphics-test"
"$work/nested-binder-test"
"$work/pie-graphics-test"
g++ -std=c++17 -pthread -rdynamic tools/tests/test_mapper_lifetime.cpp -ldl -o "$work/mapper-test"
"$work/mapper-test"

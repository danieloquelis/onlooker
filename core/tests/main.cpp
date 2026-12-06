#include <cstring>

#include "test.hpp"

int main(int argc, char** argv) {
    const char* group = argc > 1 ? argv[1] : nullptr;
    int run = 0, failed = 0;
    for (const test::Case& c : test::cases()) {
        if (group && std::strcmp(group, c.group) != 0) continue;
        int before = test::failures();
        c.run();
        run++;
        bool ok = test::failures() == before;
        if (!ok) failed++;
        std::printf("%s %s.%s\n", ok ? "ok  " : "FAIL", c.group, c.name);
    }
    if (run == 0) {
        std::printf("no tests in group %s\n", group ? group : "(all)");
        return 1;
    }
    std::printf("%d tests, %d failed\n", run, failed);
    return failed ? 1 : 0;
}

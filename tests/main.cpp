#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cstring>
#include <vector>

#include "Helpers.hpp"

#include "knit/retained/Document.hpp"
#if defined(KNIT_TEST_HAVE_YOGA)
#include "knit/retained/YogaLayout.hpp"
#endif

#if defined(KNIT_TEST_HAVE_YOGA)
namespace {
bool g_yogaByDefault = false;
}
#endif

namespace knit::retained::test {
void restoreDefaultLayoutEngine() {
#if defined(KNIT_TEST_HAVE_YOGA)
    if (g_yogaByDefault) {
        Document::setDefaultLayoutEngine([] { return makeYogaLayoutEngine(); });
        return;
    }
#endif
    Document::setDefaultLayoutEngine({});
}
} // namespace knit::retained::test

// `knit_tests --layout=yoga` runs every test with Yoga as the documents' layout engine
// (registered as a second CTest test when Knit::yoga is built).
int main(int argc, char** argv) {
    std::vector<char*> args;
    for (int i = 0; i < argc; ++i) {
        if (std::strcmp(argv[i], "--layout=yoga") == 0) {
#if defined(KNIT_TEST_HAVE_YOGA)
            g_yogaByDefault = true;
            knit::retained::test::restoreDefaultLayoutEngine();
            continue;
#else
            return 2; // asked for Yoga, but Knit::yoga isn't built
#endif
        }
        args.push_back(argv[i]);
    }
    doctest::Context context(static_cast<int>(args.size()), args.data());
    return context.run();
}

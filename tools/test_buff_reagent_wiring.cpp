// Wiring test: the reagent tells never bypass the real cast.
// Pins the two regressions t3y caught in af3c9d01b:
//   1. CastBuffSpellAction::Execute must call CastSpellAction::Execute (buffs are still cast);
//   2. CastCustomSpellAction::Execute's body must be brace-balanced (it compiles).
// Reads the sources as text: no core headers needed.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -pedantic tools/test_buff_reagent_wiring.cpp -o /tmp/test_buff_reagent_wiring
//   /tmp/test_buff_reagent_wiring

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static std::string Read(char const* path)
{
    std::ifstream in(path);
    if (!in)
    {
        std::fprintf(stderr, "FAIL: cannot open %s\n", path);
        std::exit(1);
    }
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

// The body of `bool Name::Execute(Event& event) { ... }`, brace-matched.
static std::string ExecuteBody(std::string const& src, char const* qualified)
{
    std::string const head = std::string("bool ") + qualified + "(Event& event)\n{";
    std::size_t begin = src.find(head);
    CHECK(begin != std::string::npos);
    std::size_t i = begin + head.size() - 1;
    int depth = 0;
    for (; i < src.size(); ++i)
    {
        if (src[i] == '{')
            ++depth;
        else if (src[i] == '}')
            if (--depth == 0)
                return src.substr(begin, i - begin + 1);
    }
    std::fprintf(stderr, "FAIL: unbalanced braces in %s\n", qualified);
    std::exit(1);
}

int main()
{
    std::string const buff = Read("ai/playerbot/strategy/actions/GenericSpellActions.cpp");
    std::string const body = ExecuteBody(buff, "CastBuffSpellAction::Execute");

    // Regression 1: the reagent check must not replace the cast.
    CHECK(body.find("if (!CastSpellAction::Execute(event))") != std::string::npos);
    CHECK(body.find("return false;", body.find("if (!CastSpellAction::Execute(event))")) != std::string::npos);
    // The reagent tell runs before the cast is attempted, and a stocked buff reaches it.
    std::size_t const tell = body.find("I cannot keep up");
    CHECK(tell != std::string::npos);
    CHECK(tell < body.find("if (!CastSpellAction::Execute(event))"));
    // A stocked buff still finishes the normal path.
    CHECK(body.rfind("return true;") != std::string::npos);

    std::string const cast = Read("ai/playerbot/strategy/actions/CastCustomSpellAction.cpp");
    std::string const castBody = ExecuteBody(cast, "CastCustomSpellAction::Execute");

    // Regression 2 (brace balance is implied by ExecuteBody returning): the cast is still attempted first ...
    CHECK(castBody.find("if (ai->CastSpell(spellId, target))") != std::string::npos);
    // ... and a failed cast still names the reagent to the requester.
    CHECK(castBody.find("TellMissingReagent") != std::string::npos);

    std::printf("OK: %d checks\n", checks);
    return 0;
}

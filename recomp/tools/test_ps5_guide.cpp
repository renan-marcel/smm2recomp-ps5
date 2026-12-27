// The PS5 guide's rules and text (runtime/ui/ps5menu/GuideModel.hpp, GuideText.hpp), without a console. From recomp/:
//   clang++ -std=c++17 -Wall -Wextra -g -fsanitize=address,undefined tools/test_ps5_guide.cpp -o build/test_ps5_guide && build/test_ps5_guide
#include <stdio.h>
#include <string.h>

#include "../runtime/ui/ps5menu/GuideModel.hpp"

using namespace menu_ps5;
using namespace menu_ps5::guide;

static int failures;
#define CHECK(c) do { if (!(c)) printf("FAILED line %d: %s\n", __LINE__, #c), failures++; } while (0)

static Model m;
static uint64_t now = 5000 * kMs;
static bool in(uint32_t b, int ms = 8, uint8_t ly = 128, uint8_t ry = 128, uint8_t lx = 128) {
    now += (uint64_t)ms * kMs;
    return m.input({b, lx, ly, ry}, now);
}
static bool tap(uint32_t b) { bool l = in(b); return in(0) || l; }
static void start() { m = Model(); m.open(); in(0); }

int main() {
    // the text: both languages, every topic with lines, a picture on each button line and nowhere else
    for (const Section &s : kSections) {
        CHECK(s.count > 0 && s.name.pt[0] && s.name.en[0]);
        for (int t = 0; t < s.count; t++) {
            CHECK(s.topics[t].count > 1 && s.topics[t].name.pt[0] && s.topics[t].name.en[0]);
            for (int r = 0; r < s.topics[t].count; r++) {
                const Row &w = s.topics[t].rows[r];
                CHECK(w.text.pt && w.text.pt[0] && w.text.en && w.text.en[0]);
                CHECK((w.kind == Line::Button) == (w.btn != Btn::None));
            }
        }
    }
    CHECK(sizeof kSections / sizeof *kSections == kSectionCount);

    // what is held as it opens is no press; let go and pressed, it is
    m.open();
    in(pad::Cross), in(pad::Cross);
    CHECK(!m.reading);
    in(0), in(pad::Cross);
    CHECK(m.reading);

    // the sections go around, one a press; both shoulders: none
    start();
    tap(pad::L1); CHECK(m.section == kSectionCount - 1);
    tap(pad::R1); CHECK(m.section == 0);
    in(pad::R1), in(pad::R1, 900); CHECK(m.section == 1);
    in(0), in(pad::L1 | pad::R1); CHECK(m.section == 1);

    // the topics stop at the ends; held, they repeat; each section keeps its own
    start();
    tap(pad::Up); CHECK(m.topic[0] == 0);
    in(pad::Down); CHECK(m.topic[0] == 1);
    in(pad::Down, 200); CHECK(m.topic[0] == 1);
    in(pad::Down, 200); CHECK(m.topic[0] == 2);
    in(pad::Down, 120); CHECK(m.topic[0] == 3);
    in(pad::Down, 120); CHECK(m.topic[0] == 3);
    in(0), tap(pad::R1); CHECK(m.section == 1 && m.topic[1] == 0);
    tap(pad::L1); CHECK(m.topic[0] == 3);
    in(pad::Up | pad::Down); CHECK(m.topic[0] == 3);

    // the left stick is the D-pad
    start();
    in(0, 8, 255); CHECK(m.topic[0] == 1);
    in(0, 8, 255); CHECK(m.topic[0] == 1);
    in(0), in(0, 8, 0); CHECK(m.topic[0] == 0);
    in(0), in(0, 8, 128, 128, 255); CHECK(m.reading);
    in(0), in(0, 8, 128, 128, 0); CHECK(!m.reading);

    // the scroll: the right stick anywhere, the D-pad in the text; within the text; another topic starts at its top
    start();
    m.set_max_scroll(100);
    in(0, 40, 128, 255); CHECK(m.scroll > 0 && m.topic[0] == 0);
    for (int i = 0; i < 50; i++) in(0, 40, 128, 255);
    CHECK(m.scroll == 100);
    in(0, 60000, 128, 0); CHECK(m.scroll > 0);  // (a long wait is not a long scroll)
    m.set_max_scroll(10); CHECK(m.scroll == 10);
    tap(pad::Down); CHECK(m.scroll == 0 && m.topic[0] == 1);
    m.set_max_scroll(100);
    tap(pad::Cross);
    in(pad::Down, 40), in(pad::Down, 40); CHECK(m.scroll > 0 && m.topic[0] == 1);
    m.set_max_scroll(-50); CHECK(m.scroll == 0 && m.max_scroll == 0);

    // Circle: out of the text, then twice to leave; the wait ends, or another button ends it
    start();
    tap(pad::Cross);
    CHECK(!tap(pad::Circle) && !m.reading && !m.leave_until);
    CHECK(!tap(pad::Circle) && m.leave_until);
    CHECK(tap(pad::Circle));
    start();
    CHECK(!tap(pad::Circle));
    in(0, 2100);
    CHECK(!m.leave_until && !tap(pad::Circle));
    tap(pad::Down);
    CHECK(!tap(pad::Circle));

    // opened again: the list, where it was
    start();
    tap(pad::R1), tap(pad::Down), tap(pad::Cross);
    m.open();
    CHECK(m.section == 1 && m.topic[1] == 1 && !m.reading && !m.leave_until && !m.synced);
    puts(failures ? "FAILED" : "all passed");
    return failures != 0;
}

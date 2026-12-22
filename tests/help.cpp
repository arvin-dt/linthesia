// Every topic of Help can be drawn, and its tabs fit

#include "harness.h"

int main(int argc, char **argv) {
  StartGame(argc, argv);
  Start(new HelpState(NewState()));
  HelpState *help = Is<HelpState>();
  REQUIRE(help);
  CHECK(!help->m_tabs.empty());

  for (size_t i = 0; i < help->m_tabs.size(); ++i) {
    CHECK(help->m_tabs[i].x + help->m_tabs[i].w <= state_manager->GetStateWidth());
    Click(help->m_tabs[i]);
    CHECK(static_cast<size_t>(help->m_topic) == i);
    Screenshot(STRING("help-" << i));

    // Long ones scroll to their last entry, and fit on the way
    const size_t count = help->Arrange().texts.size();
    for (size_t step = 0; step <= count; ++step) {
      const HelpState::Arranged a = help->Arrange();
      CHECK(a.size >= 11 && a.shown >= 1);
      if (help->m_first + a.shown >= count)
        break;
      Press(KeyDown);
    }
    const HelpState::Arranged a = help->Arrange();
    CHECK(help->m_first + a.shown == count);
    if (help->m_first > 0)
      Screenshot(STRING("help-" << i << "-end"));
    Press(KeyUp);
    while (help->m_first > 0)
      Press(KeyUp);
  }
  Finish();
}

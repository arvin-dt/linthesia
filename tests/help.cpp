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
  }
  Finish();
}

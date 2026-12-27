#pragma once
#include <atomic>

class WifiLink {
  public:
    enum State { Idle, Connected, Disconnected };
    void publish(State state) { pending.store(state); }
    State take() { return pending.exchange(Idle); }

  private:
    std::atomic<State> pending{Idle};
};

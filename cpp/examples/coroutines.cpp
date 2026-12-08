#include <coroutine>

struct Task {
  struct promise_type {
    Task get_return_object();
    std::suspend_never initial_suspend();
    std::suspend_never final_suspend() noexcept;
    void return_void();
    void unhandled_exception();
    std::suspend_always yield_value(int Value);
  };
};

Task produceValue() {
  co_await std::suspend_never{};
  co_yield 42;
  co_return;
}

struct ReadyValue {
  bool await_ready() const noexcept;
  void await_suspend(std::coroutine_handle<>) const noexcept;
  bool await_resume() const noexcept;
};

Task awaitInCondition() {
  if (co_await ReadyValue{})
    co_return;
  co_yield 1;
}

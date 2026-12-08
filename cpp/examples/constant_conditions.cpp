bool check() noexcept;
void tick() noexcept;

bool shortCircuitAnd() { return false && check(); }

bool shortCircuitOr() { return true || check(); }

void repeatForever() {
  while (1 < 2)
    tick();
}

void repeatUntilBreak(bool Stop) {
  while (true) {
    if (Stop)
      break;
    tick();
  }
}

void evaluateBeforeBranching(bool &Flag) {
  if ((Flag = false, true))
    tick();
}

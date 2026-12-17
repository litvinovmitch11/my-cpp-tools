int fib(int n) {
  int a = 0, b = 1, c, i;
  if (n < 2)
    return n;

  for (i = 1; i < n; i++) {
    c = a + b;
    a = b;
    b = c;
  }
  return c;
}

int earlyReturn(bool p) {
  if (p)
    return 1;
  return 0;
}

int explicitElse(bool p) {
  if (p)
    return 1;
  else
    return 0;
}

int nestedLoop(int n, bool stop) {
  while (n > 0) {
    if (stop)
      return 1;
    --n;
  }
  return 0;
}

int breakInnerLoop(int n, bool stop) {
  while (n > 0) {
    while (stop)
      break;
    --n;
  }
  return 0;
}

int postTestLoop(int n, bool again) {
  do {
    --n;
    if (n == 0)
      break;
  } while (again);
  return n;
}

int compoundCondition(bool left, bool right) {
  if (left && right)
    return 1;
  return 0;
}

int resolvedCondition(bool p) {
  if (true || p)
    return 1;
  return 0;
}

int negatedChoice(bool p) { return !p ? 1 : 0; }

int switchFallthrough(int value) {
  switch (value) {
  case 0:
  case 1:
    value += 2;
    [[fallthrough]];
  case 2:
    ++value;
    value *= 2;
    break;
  default:
    --value;
  }
  return value;
}

int defaultOnly(int value) {
  switch (value) {
  default:
    return 1;
  }
}

int jumpToBranch(bool p) {
  if (p)
    goto target;
  if (!p) {
  target:
    return 1;
  }
  return 0;
}

void unknown();

int handlerScope(bool p) {
  try {
    if (p)
      unknown();
  } catch (...) {
    return 1;
  }
  return 0;
}

int nestedCaseLabels(int value) {
  switch (value) {
    {
    target:
    [[likely]] case 1:
      value++;
      value *= 2;
    }
    value -= 3;
    break;
  default:
    value = 5;
  }
  return value;
}

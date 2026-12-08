int combine(int Left, int Right) {
  const int Product = Left * Right;
  const int Magnitude = Product < 0 ? -Product : Product;
  return static_cast<int>(Magnitude + 1.5);
}

bool compare(const char *Text, char Initial) {
  return Text != nullptr && Text[0] == Initial;
}

int potentiallyThrowing();

int unevaluatedExpressions() {
  return noexcept(potentiallyThrowing()) + sizeof(potentiallyThrowing());
}

int *storage();
int nextValue();

void assignmentOrder() { storage()[0] = nextValue(); }

bool assignmentCondition() {
  if ((storage()[0] = nextValue()))
    return true;
  return false;
}

int parenthesizedExpressions(int Value) {
  if (((Value > 2)))
    return (Value / 42);
  return Value + 1;
}

int combineArrayInitializers(int Value) {
  int First[4] = {++Value, nextValue()};
  const int Nested[2][2] = {{1, 2}, {3}};
  int Single{7};
  return First[0] + Nested[1][1] + Single;
}

void assignmentWithSideEffect(int Value) { storage()[0] = Value++; }

int directInitializedCall() {
  int Result = nextValue();
  return Result;
}

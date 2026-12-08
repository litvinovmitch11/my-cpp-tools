int nextValue();
void consume(int Value = nextValue()) noexcept;

bool throwingTestArm(bool Flag) {
  if (Flag ? true : throw 1)
    return true;
  return false;
}

double throwingValueArm(bool Flag, int Value) {
  return Flag ? static_cast<double>(nextValue()) : Value;
}

int &conditionalReference(bool Flag, int &Left, int &Right) {
  return Flag ? (Left) : Right;
}

void conditionalVoidReturn(bool Flag) { return Flag ? consume(1) : consume(2); }

unsigned sequencedShift(unsigned &Value) { return Value++ << nextValue(); }

using Callback = void (*)(int);
void sequencedIndirectCall(Callback &CallbackSlot) {
  CallbackSlot(nextValue());
}

void defaultArgumentTermination() noexcept { consume(); }

int defaultArgumentCaught() noexcept {
  try {
    consume();
  } catch (...) {
    return -1;
  }
  return 0;
}

double explicitConversion(double Value) { return static_cast<int>(Value); }

int &explicitReferenceConversion(int &Value) {
  return static_cast<int &>(Value);
}

struct Pair {
  int Left;
  int Right;
};

void structuredRange(Pair (&Rows)[2]) {
  for (auto &[Left, Right] : Rows)
    Left += Right;
}

void matrixRange(int (&Rows)[2][3]) {
  for (auto &Row : Rows)
    ++Row[0];
}

template <unsigned N> void dependentArrayRange(int (&Values)[N]) {
  for (int &Value : Values)
    ++Value;
}

template <class Range> void dependentProtocol(Range &Values) {
  for (auto &&Value : Values)
    ++Value;
}

#define SOURCE_NAME __FILE__
const char *directSourceName() { return SOURCE_NAME; }
const char *contextualSourceName() {
  const auto Name = [] { return "Source: " SOURCE_NAME; };
  return Name();
}

template <typename T> T nestedKnownSelector(T Left, T Right) {
  return Left < Right ? Right : 1 < 0 ? Right + 1 : Left;
}

template <typename T> T nestedRepeatedSelector(T Left, T Right) {
  return Left < Right ? Right : (Left < Right ? 1 : Right + 1);
}

double nestedConvertedValue(bool Outer, bool Inner, int A, int B, double C) {
  return Outer ? (Inner ? A : B) : C;
}

double nestedConvertedInitializer(bool Outer, bool Inner, int A, int B,
                                  double C) {
  const double Result = Outer ? (Inner ? A : B) : C;
  return Result;
}

int returnOrThrow(bool Flag, int Value) { return Flag ? Value : throw 1; }

int selectorWithSideEffect(bool &Flag) { return (Flag = false, 1 < 0) ? 1 : 2; }

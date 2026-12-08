int parse(int Value);

int parseOrDefault(int Value) {
  try {
    if (Value < 0)
      throw Value;
    return parse(Value);
  } catch (int) {
    return 0;
  }
}

int normalize(int Value) {
  if (Value < 0)
    goto Reset;
  return Value;

Reset:
  return 0;
}

int firstMatchingHandler() {
  try {
    try {
      throw 7;
    } catch (double) {
      return -1;
    }
  } catch (const int &Error) {
    return Error;
  } catch (...) {
    return -2;
  }
}

int emptyHandler() {
  try {
    throw 7;
  } catch (int) {
  }
  return 0;
}

struct ErrorObject {
  ErrorObject();
  ErrorObject(const ErrorObject &);
};

void catchByValueWithoutName() {
  try {
    throw ErrorObject{};
  } catch (ErrorObject) {
  }
}

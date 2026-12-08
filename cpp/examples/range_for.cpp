int sumValues(const int (&Values)[3]) {
  int Result = 0;
  for (const int Value : Values)
    Result += Value;
  return Result;
}

struct Iterator {
  int operator*() const;
  Iterator &operator++();
  bool operator!=(const Iterator &) const;
};

struct ThrowingRange {
  Iterator begin();
  Iterator end();
};

int sumThrowingRange(ThrowingRange &Range) {
  int Result = 0;
  try {
    for (const int Value : Range)
      Result += Value;
  } catch (...) {
    return -1;
  }
  return Result;
}

namespace adl_range {

struct Sentinel {};
struct Iterator {
  int &operator*() const noexcept;
  Iterator &operator++() noexcept;
  bool operator!=(Sentinel) const noexcept;
};

struct Range {};
Iterator begin(Range &) noexcept;
Sentinel end(Range &) noexcept;

} // namespace adl_range

int sumAdlRange(adl_range::Range &Range) {
  int Result = 0;
  for (int &Item : Range) {
    if (Item < 0)
      continue;
    Result += Item;
  }
  return Result;
}

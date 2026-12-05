struct Iterator {
  int operator*() const noexcept;
  Iterator &operator++() noexcept;
  bool operator!=(const Iterator &) const;
};

struct Range {
  Iterator begin() noexcept;
  Iterator end() noexcept;
};

int sumRange(Range &Values) {
  int Result = 0;
  for (int Value : Values)
    Result += Value;
  return Result;
}

int endpoint();

struct RangeWithDefault {
  Iterator begin(int = endpoint()) noexcept;
  Iterator end() noexcept;
};

int sumRangeWithDefault(RangeWithDefault &Values) {
  int Result = 0;
  for (int Value : Values)
    Result += Value;
  return Result;
}

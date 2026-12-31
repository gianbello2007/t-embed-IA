#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <algorithm>
using std::min; using std::max;
// The real header takes this name away from everyone.
#define word(...) makeWord(__VA_ARGS__)
#define TL_DATUM 0
#define TC_DATUM 1
#define TR_DATUM 2
